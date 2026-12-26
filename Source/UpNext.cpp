#include "UpNext.h"

#include "Library.h"
#include "Pace.h"
#include "Photon/Kept.h"
#include "Skips.h"

#include <Glassier/Components/Primitives.h>
#include <Glassier/Symbol/Name.h>
#include <Glassier/UI.h>
#include <GlassierApp/App.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <thread>
#include <utility>

namespace Lumen {

using namespace Glassier;
namespace C = Glassier::Components;
using namespace Glassier::UI;
using Runtime::Element;
using Runtime::State;

// What the thread that looks for the next one has of the card; it may outlive it.
struct UpNext::Board {
    mutable std::mutex mutex;
    std::stop_source stop;
    std::function<void()> redraw;   // null: the card went
    std::optional<Following> found;
    std::optional<double> credits;
};

namespace {

constexpr double kWidth = 372.0, kHeight = 140.0, kEdge = 16.0, kInside = 12.0, kPictureWidth = 144.0, kPictureHeight = 81.0;
constexpr Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};

double WidthIn(Size body) { return std::min(kWidth, body.width - 2.0 * kEdge); }

Color White(float opacity) { return {1.0f, 1.0f, 1.0f, opacity}; }

C::ControlOverlay Words(std::string text, double size, const Color& color, bool bold = false) {
    C::ControlOverlay look;
    look.text = std::move(text), look.pointSize = size, look.color = color, look.bold = bold;
    return look;
}

Element Rounded(const Color& color, double radius) {
    C::ControlOverlay look;
    look.color = color, look.cornerRadius = radius, look.continuous = true;
    return C::Shape(C::ShapeKind::RoundedRectangle, std::move(look));
}

} // namespace

UpNext::UpNext(Media& media, const Place& place, std::vector<Photon::Addon> addOns, std::filesystem::path assets, Actions actions)
    : media_(media), actions_(std::move(actions)), board_(std::make_shared<Board>()), model_(std::make_shared<OfferModel>()), from_(OfferedFrom(media.Chapters(), media.Duration())),
      pageFrom_(OfferedFrom(media.Chapters(), media.Duration(), PostPlay::kBeforeEnd)),
      begins_(!StandsIn(place, media.Duration())) {
    board_->redraw = actions_.redraw;
    model_->play = [this] { Play(); }, model_->putAway = [this] { PutAway(); };
    struct View {
        std::shared_ptr<OfferModel> model;
        State<int> revision = 0;
        Element body() const {
            model->cardChanged = [revision = revision] { revision.Set(*revision + 1); };
            (void)*revision;
            const Offer& offer = model->offer;
            const double words = offer.width - 3.0 * kInside - kPictureWidth, button = (offer.width - 3.0 * kInside) * 0.5;
            Element picture = Rounded(White(0.1f), 8.0);
            if (offer.picture) {
                C::ControlOverlay look;
                look.picture = offer.picture, look.pictureKey = "next episode", look.cornerRadius = 8.0, look.continuous = true;
                picture = C::Picture(std::move(look));
            } else {
                picture = std::move(picture).Overlay(C::SymbolImage("film"_symbol, 24.0, Symbol::MediumLightScalars, White(0.35f)));
            }
            std::vector<Element> lines{C::TextLine(Words(offer.episode.empty() ? "Next Episode" : "Next Episode \xC2\xB7 " + offer.episode, 11.0, White(0.65f)))};
            if (!offer.title.empty()) lines.push_back(C::TextBlock(Words(offer.title, 15.0, kWhite, true), {.limit = 2, .widest = words}));
            if (!offer.note.empty()) lines.push_back(C::TextBlock(Words(offer.note, 12.0, White(0.8f)), {.limit = 2, .widest = words}));
            return VStack({Leading, kInside},
                          HStack({.alignment = Top, .spacing = kInside}, std::move(picture).Frame(kPictureWidth, kPictureHeight),
                                 VStack({Leading, 3.0}, std::move(lines)).Frame(words, kPictureHeight, {Leading, Top})),
                          HStack({.spacing = kInside}, CardButton(offer.opening ? "Opening\xE2\x80\xA6" : offer.refused ? "Try Again" : "Play Now", true, button, model->play),
                                 CardButton(offer.opening ? "Cancel" : "Not Now", false, button, model->putAway)))
                .Padding(kInside)
                .Frame(offer.width, kHeight, {Leading, Top})
                .Background(Rounded({0.0f, 0.0f, 0.0f, 0.78f}, 18.0));
        }
        bool operator==(const View& other) const { return model == other.model; }
    };
    page_ = std::make_unique<PostPlay>(assets, model_);
    card_ = std::make_unique<FilmCard>(std::move(assets), View{model_}, [](Size body) { return Size{WidthIn(body), kHeight}; });
    if (!from_) return;
    // The sound is read of files alone, as for an opening.
    if (!place.Remote() && media.HasSound() && !CreditsOf(media.Chapters(), media.Duration())) unread_ = place.file;
    std::thread([board = board_, place, addOns = std::move(addOns), stop = board_->stop.get_token()] {
        std::optional<Following> found = FindFollowing(place, addOns, stop);
        const std::lock_guard<std::mutex> lock(board->mutex);
        if (!found || !board->redraw) return;
        board->found = std::move(found);
        board->redraw();
    }).detach();
}

void UpNext::SeekCredits() {
    if (!unread_.empty() && media_.Position() >= media_.Duration() * 0.5 && Next())
        std::thread([board = board_, file = std::exchange(unread_, {}), stop = board_->stop.get_token()] {
            KeepBehind();
            const std::filesystem::path data = App::DataFolder();
            const std::optional<double> credits = FindCredits(file, data.empty() ? data : data / "Lumen" / "Sounds", stop);
            const std::lock_guard<std::mutex> lock(board->mutex);
            if (!credits || !board->redraw) return;
            board->credits = credits;
            board->redraw();
        }).detach();
    const std::lock_guard<std::mutex> lock(board_->mutex);
    if (const std::optional<double> credits = std::exchange(board_->credits, std::nullopt)) from_ = std::min(*from_, *credits), pageFrom_ = std::min(*pageFrom_, *credits);
}

UpNext::~UpNext() {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->redraw = nullptr, board_->stop.request_stop();
}

std::optional<Following> UpNext::Next() const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    return board_->found;
}

bool UpNext::Offered() const { return from_ && !away_ && (opening_ || media_.Ended() || media_.Position() >= *(paged_ ? pageFrom_ : from_)) && Next(); }

bool UpNext::Opening() const { return opening_; }

void UpNext::Play() { Open(false); }

void UpNext::Open(bool byItself) {
    const std::optional<Following> next = Next();
    if (!next || opening_) return;
    opening_ = true, refused_ = away_ = false;
    actions_.open(*next, byItself);
    actions_.redraw();
}

void UpNext::PutAway() {
    if (opening_) actions_.giveUp();
    opening_ = refused_ = false, away_ = true;
    actions_.redraw();
}

void UpNext::Refused(std::string why) {
    if (!opening_) return;
    opening_ = false, refused_ = !why.empty(), why_ = std::move(why);
    actions_.redraw();
}

void UpNext::AskPictures(const Following& next) {
    if (!stills_) stills_ = std::make_unique<Stills>(actions_.redraw);
    const auto ask = [&](const char* key, const std::string& picture, int width, int height, bool fit) {
        StillRequest request;
        request.key = key, request.width = width, request.height = height, request.fit = fit;
        if (picture.starts_with("https://") || picture.starts_with("http://")) request.fetch = [picture](std::stop_token stop) { return Photon::FetchPicture(picture, std::move(stop)); };
        else if (!picture.empty()) request.file = PathOf(picture);
        else if (!fit) request.file = next.file, request.part = 0.1;   // its first pictures are often black
        if (request.fetch || !request.file.empty()) stills_->Ask(std::move(request));
    };
    if (!paged_) return ask("next", next.still, static_cast<int>(std::lround(kPictureWidth * 2.0)), static_cast<int>(std::lround(kPictureHeight * 2.0)), false);
    ask("backdrop", next.backdrop.empty() ? next.still : next.backdrop, 1920, 1080, false);
    ask("logo", next.logo, 588, 176, true);
}

// What the card and the page say now.
void UpNext::Tell(const Stage& stage) {
    const std::optional<Following> next = Next();
    Offer now;
    now.episode = next->episode, now.title = next->title, now.width = WidthIn(stage.body), now.across = stage.body.width, now.down = stage.body.height, now.scale = stage.scale;
    now.opening = opening_, now.refused = refused_;
    if (refused_) now.note = why_;
    else if (!opening_ && !paged_ && Begins() && !media_.Ended()) {
        const double left = (media_.Duration() - media_.Position()) / std::max(media_.Rate(), 0.1);
        now.note = "Starts in " + std::to_string(std::max(1, static_cast<int>(std::ceil(left)))) + " s";
    }
    if (Counts()) now.left = std::ceil(std::clamp(1.0 - counted_ / PostPlay::kCountdown, 0.0, 1.0) * PostPlay::kSteps) / PostPlay::kSteps;
    const auto picture = [&](const char* key) {
        const std::shared_ptr<const Still> still = stills_->Find(key);
        return still ? still->picture : nullptr;
    };
    now.picture = picture("next"), now.backdrop = picture("backdrop"), now.logo = picture("logo");
    if (now == model_->offer) return;
    model_->offer = std::move(now);
    if (model_->cardChanged) model_->cardChanged();
    if (model_->pageChanged) model_->pageChanged();
}

bool UpNext::UpdatePage(const Stage& stage, bool page, std::vector<Render::Layer*>& order, std::string* error) {
    constexpr double kAhead = 15.0;   // the pictures are there when they are shown
    paged_ = page;
    SeekCredits();
    const std::optional<double> from = page ? pageFrom_ : from_;
    // Gone back in the film, it is offered again.
    if (away_ && from && media_.Position() < *from) away_ = false;
    const bool offered = Offered();
    if (!offered) counted_ = 0.0;
    if (countedAt_ && Counts()) counted_ += stage.now - *countedAt_;
    // It stands while the film is paused.
    countedAt_ = Counts() && (media_.Ended() || !media_.Paused()) ? std::optional(stage.now) : std::nullopt;
    if (offered && !opening_ && !refused_ && Begins() && (page ? counted_ >= PostPlay::kCountdown : media_.Ended() && !media_.Paused())) Open(true);
    if (from && media_.Position() >= *from - kAhead)
        if (const std::optional<Following> next = Next()) AskPictures(*next);
    if (offered) Tell(stage);
    return page_->Update(stage, offered && page, order, error);
}

bool UpNext::Update(const Stage& stage, double bottom, std::vector<Render::Layer*>& order, std::string* error) { return card_->Update(stage, Offered() && !paged_, bottom, order, error); }

std::optional<double> UpNext::Wake() const { return countedAt_ ? std::optional(PostPlay::kCountdown / PostPlay::kSteps) : std::nullopt; }

bool UpNext::Pointer(Runtime::PointerPhase phase, Point at, const Rect& film) {
    if (!page_->Shown()) return card_->Pointer(phase, at);
    page_->Pointer(phase, at, media_.Ended() ? nullptr : &film);
    return true;
}

bool UpNext::Key(Runtime::Key key, Runtime::KeyPhase phase) {
    if ((key != Runtime::Key::Return && key != Runtime::Key::Escape) || !Offered()) return false;
    if (phase == Runtime::KeyPhase::Down) key == Runtime::Key::Return ? Play() : PutAway();
    return true;
}

} // namespace Lumen

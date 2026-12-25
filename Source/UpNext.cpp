#include "UpNext.h"

#include "Controls/Look.h"
#include "Library.h"
#include "Photon/Kept.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/UI.h>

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
};

struct UpNext::Model {
    std::string episode, title, note;   // the note: when it begins, or why it did not
    std::shared_ptr<const Image> picture;
    double width = 0.0;
    bool opening = false, refused = false;
    std::function<void()> play, putAway, changed;
};

namespace {

constexpr double kWidth = 372.0, kHeight = 140.0, kEdge = 16.0, kInside = 12.0, kPictureWidth = 144.0, kPictureHeight = 81.0;
constexpr Color kWhite{1.0f, 1.0f, 1.0f, 1.0f}, kBlack{0.0f, 0.0f, 0.0f, 1.0f};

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

struct Button {
    std::string title;
    bool main = false;
    double width = 0.0;
    std::function<void()> action;
    State<bool> pressed = false, pointed = false;
    Element body() const {
        const float light = main ? (*pressed ? 0.75f : 1.0f) : *pressed ? 0.3f : *pointed ? 0.22f : 0.14f;
        return C::TextLine(Words(title, 13.0, main ? kBlack : kWhite, true))
            .Frame(width, 28.0)
            .Background(C::Shape(C::ShapeKind::Capsule, White(light)))
            .Overlay(C::TapArea(action, [pressed = pressed](bool down) { pressed.Set(down); }, [pointed = pointed](bool in) { pointed.Set(in); }));
    }
    bool operator==(const Button& other) const { return title == other.title && main == other.main && width == other.width; }
};

} // namespace

UpNext::UpNext(Media& media, const Place& place, std::vector<Photon::Addon> addOns, std::filesystem::path assets, Actions actions)
    : media_(media), assets_(std::move(assets)), actions_(std::move(actions)), board_(std::make_shared<Board>()), model_(std::make_shared<Model>()), from_(OfferedFrom(media.Chapters(), media.Duration())),
      begins_(!StandsIn(place, media.Duration())) {
    board_->redraw = actions_.redraw;
    model_->play = [this] { Play(); }, model_->putAway = [this] { PutAway(); };
    struct View {
        std::shared_ptr<Model> model;
        State<int> revision = 0;
        Element body() const {
            model->changed = [revision = revision] { revision.Set(*revision + 1); };
            (void)*revision;
            const double words = model->width - 3.0 * kInside - kPictureWidth, button = (model->width - 3.0 * kInside) * 0.5;
            Element picture = Rounded(White(0.1f), 8.0);
            if (model->picture) {
                C::ControlOverlay look;
                look.picture = model->picture, look.pictureKey = "next episode", look.cornerRadius = 8.0, look.continuous = true;
                picture = C::Picture(std::move(look));
            } else {
                picture = std::move(picture).Overlay(C::SymbolImage("film", 24.0, Symbol::MediumLightScalars, White(0.35f)));
            }
            std::vector<Element> lines{C::TextLine(Words(model->episode.empty() ? "Next Episode" : "Next Episode \xC2\xB7 " + model->episode, 11.0, White(0.65f)))};
            if (!model->title.empty()) lines.push_back(C::TextBlock(Words(model->title, 15.0, kWhite, true), {.limit = 2, .widest = words}));
            if (!model->note.empty()) lines.push_back(C::TextBlock(Words(model->note, 12.0, White(0.8f)), {.limit = 2, .widest = words}));
            return VStack({Leading, kInside},
                          HStack({.alignment = Top, .spacing = kInside}, std::move(picture).Frame(kPictureWidth, kPictureHeight),
                                 VStack({Leading, 3.0}, std::move(lines)).Frame(words, kPictureHeight, {Leading, Top})),
                          HStack({.spacing = kInside}, Element(Button{model->opening ? "Opening\xE2\x80\xA6" : model->refused ? "Try Again" : "Play Now", true, button, model->play}),
                                 Element(Button{model->opening ? "Cancel" : "Not Now", false, button, model->putAway})))
                .Padding(kInside)
                .Frame(model->width, kHeight, {Leading, Top})
                .Background(Rounded({0.0f, 0.0f, 0.0f, 0.78f}, 18.0));
        }
        bool operator==(const View& other) const { return model == other.model; }
    };
    view_ = std::make_unique<C::HostingView>(View{model_}, [this](Size body) {
        const double width = std::min(kWidth, body.width - 2.0 * kEdge);
        return Rect{body.width - width - kEdge, std::max(body.height - bottom_ - kHeight, 0.0), width, kHeight};
    });
    if (!from_) return;
    std::thread([board = board_, place, addOns = std::move(addOns), stop = board_->stop.get_token()] {
        std::optional<Following> found = FindFollowing(place, addOns, stop);
        const std::lock_guard<std::mutex> lock(board->mutex);
        if (!found || !board->redraw) return;
        board->found = std::move(found);
        board->redraw();
    }).detach();
}

UpNext::~UpNext() {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->redraw = nullptr, board_->stop.request_stop();
}

std::optional<Following> UpNext::Next() const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    return board_->found;
}

bool UpNext::Offered() const { return from_ && !away_ && (model_->opening || media_.Ended() || media_.Position() >= *from_) && Next(); }

bool UpNext::Opening() const { return model_->opening; }

void UpNext::Play() {
    const std::optional<Following> next = Next();
    if (!next || model_->opening) return;
    model_->opening = true, model_->refused = away_ = false;
    actions_.open(*next);
    actions_.redraw();
}

void UpNext::PutAway() {
    if (model_->opening) actions_.giveUp();
    model_->opening = model_->refused = false, away_ = true;
    actions_.redraw();
}

void UpNext::Refused(std::string why) {
    if (!model_->opening) return;
    model_->opening = false, model_->refused = !why.empty(), model_->note = std::move(why);
    actions_.redraw();
}

// What the card says now.
void UpNext::Tell(const Stage& stage) {
    const std::optional<Following> next = Next();
    Model now = *model_;
    now.episode = next->episode, now.title = next->title, now.width = std::min(kWidth, stage.body.width - 2.0 * kEdge);
    if (!now.refused) {
        now.note.clear();
        const double left = (media_.Duration() - media_.Position()) / std::max(media_.Rate(), 0.1);
        if (!now.opening && begins_ && PlaysOn() && !media_.Ended()) now.note = "Starts in " + std::to_string(std::max(1, static_cast<int>(std::ceil(left)))) + " s";
    }
    if (!stills_) {
        const int width = static_cast<int>(std::lround(kPictureWidth * 2.0)), height = static_cast<int>(std::lround(kPictureHeight * 2.0));
        StillRequest request;
        request.key = "next", request.width = width, request.height = height;
        if (next->still.starts_with("https://") || next->still.starts_with("http://")) request.fetch = [address = next->still](std::stop_token stop) { return Photon::FetchPicture(address, std::move(stop)); };
        else if (!next->still.empty()) request.file = PathOf(next->still);
        else request.file = next->file, request.part = 0.1;   // its first pictures are often black
        stills_ = std::make_unique<Stills>(actions_.redraw);
        if (request.fetch || !request.file.empty()) stills_->Ask(std::move(request));
    }
    if (!now.picture)
        if (const std::shared_ptr<const Still> still = stills_->Find("next")) now.picture = still->picture;
    const bool same = now.episode == model_->episode && now.title == model_->title && now.note == model_->note && now.width == model_->width && now.picture == model_->picture && now.opening == told_.first && now.refused == told_.second;
    told_ = {now.opening, now.refused};
    *model_ = std::move(now);
    if (!same && model_->changed) model_->changed();
}

bool UpNext::Update(const Stage& stage, double bottom, std::vector<Render::Layer*>& order, std::string* error) {
    // Gone back in the film, it is offered again.
    if (away_ && from_ && media_.Position() < *from_) away_ = false;
    const bool offered = Offered();
    if (offered && !model_->opening && !model_->refused && media_.Ended() && !media_.Paused() && begins_ && PlaysOn()) Play();
    shown_.To(offered ? 1.0 : 0.0, stage.now);
    const double opacity = shown_.Value(stage.now);
    if (!offered && opacity <= 0.0) {
        Release();
        return true;
    }
    if (offered) Tell(stage);
    const auto font = Asset::SystemFont(assets_);
    if (!measure_) measure_ = C::MakeSystemLabelMeasure(font, error, assets_);
    if (!measure_ || (!made_ && !view_->PrepareLayers(stage.renderer.Context(), font, assets_, error))) return false;
    made_ = true, bottom_ = bottom;
    view_->Layout(stage.body, {kOverFilm, true, stage.scale, measure_});
    view_->UpdateLayers(stage.renderer.Layers(), stage.body, stage.scale, stage.now);
    view_->Root().SetOpacity(static_cast<float>(opacity));
    order.push_back(&view_->Root());
    return true;
}

void UpNext::Release() {
    if (made_) view_->ReleaseLayers();
    made_ = false;
}

bool UpNext::Moving() const { return shown_.Moving(Now()) || (made_ && (view_->NeedsFrame() || !Offered())); }

bool UpNext::Pointer(Runtime::PointerPhase phase, Point at) {
    using Phase = Runtime::PointerPhase;
    if (!made_ || !Offered()) return std::exchange(taken_, false);
    const Point from = view_->Origin();
    const bool over = at.x >= from.x && at.x < from.x + model_->width && at.y >= from.y && at.y < from.y + kHeight;
    if (phase == Phase::Down) taken_ = over;
    const bool its = taken_ && (phase == Phase::Down || phase == Phase::Drag || phase == Phase::Up || phase == Phase::Cancel);
    if (phase == Phase::Up || phase == Phase::Cancel) taken_ = false;
    view_->OnPointer(phase, at);
    return its;
}

bool UpNext::Key(Runtime::Key key, Runtime::KeyPhase phase) {
    if ((key != Runtime::Key::Return && key != Runtime::Key::Escape) || !Offered()) return false;
    if (phase == Runtime::KeyPhase::Down) key == Runtime::Key::Return ? Play() : PutAway();
    return true;
}

} // namespace Lumen

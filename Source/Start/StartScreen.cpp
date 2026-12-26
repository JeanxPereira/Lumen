#include "Start/StartScreen.h"

#include "Controls/Ramp.h"
#include "Photon/Kept.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Runtime/Animation.h>
#include <Glassier/Symbol/Name.h>
#include <Glassier/UI.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace Lumen {

using namespace Glassier;

struct StartFilm {
    Seen seen;
    std::string key;   // Seen::Key
    std::string smallKey, largeKey;
    std::shared_ptr<const Still> small, large;
    bool operator==(const StartFilm&) const = default;
};

struct StartModel {
    StartLayout layout = StartLayout::Stage;
    std::vector<StartFilm> films;
    std::size_t selected = 0;
    bool keyboard = false;   // the arrows were used: the shelf marks the film chosen
    Size body;
    double top = 0.0;        // the title bar's height
    std::shared_ptr<Components::ScrollModel> scroll = std::make_shared<Components::ScrollModel>();
    std::string opening, refused, why;   // the add-on's film being opened, by its key, and the one that did not with the reason
    // By their keys: a film's place changes when another goes.
    std::function<void(const std::string&)> open, select;
    std::function<void()> choose, library, giveUp;
    std::function<void()> changed;   // the view's: described again
};

namespace {

namespace C = Glassier::Components;
using Runtime::Element;
using Runtime::State;
using namespace Glassier::UI;

constexpr double kRatio = 16.0 / 9.0, kMargin = 40.0;
constexpr Color kWhite{1.0f, 1.0f, 1.0f, 1.0f}, kBlack{0.0f, 0.0f, 0.0f, 1.0f};
// From one film to the next.
const Runtime::Animation kMotion = Runtime::Animation::Spring(0.45, 0.9);
constexpr double kMotionLasts = 0.8;
constexpr std::size_t kRoom = 12;   // the films the stage and the light turn through

Color White(double opacity) { return {1.0f, 1.0f, 1.0f, static_cast<float>(opacity)}; }

Element Line(std::string text, double size, double opacity, bool bold = false, bool medium = false) {
    C::ControlOverlay look;
    look.text = std::move(text), look.pointSize = size, look.color = White(opacity), look.bold = bold, look.medium = medium;
    return C::TextLine(std::move(look));
}

Element Shown(const std::shared_ptr<const Image>& picture, const std::string& key, double radius = 0.0) {
    C::ControlOverlay look;
    look.picture = picture, look.pictureKey = key, look.cornerRadius = radius, look.continuous = radius > 0.0;
    return C::Picture(std::move(look));
}

Element Filled(const Color& color, double radius = 0.0) {
    C::ControlOverlay look;
    look.color = color, look.cornerRadius = radius, look.continuous = radius > 0.0;
    return C::Shape(radius > 0.0 ? C::ShapeKind::RoundedRectangle : C::ShapeKind::Rectangle, std::move(look));
}

// The film's picture, the large one when `large`; a film without one is a dark card with a symbol.
Element FilmPicture(const StartFilm& film, bool large, double radius) {
    if (large && film.large && film.large->picture) return Shown(film.large->picture, film.largeKey, radius);
    if (film.small && film.small->picture) return Shown(film.small->picture, film.smallKey, radius);
    Element card = Filled({0.16f, 0.16f, 0.17f, 1.0f}, radius);
    return film.small ? std::move(card).Overlay(C::SymbolImage("film"_symbol, 34.0, Symbol::MediumLightScalars, White(0.35))) : std::move(card);
}

Element ProgressLine(double played) {
    return ZStack(Runtime::Alignment{Leading, Center},
                  {C::Shape(C::ShapeKind::Capsule, White(0.3)),
                   Runtime::GeometryReader([played](const Runtime::GeometryProxy& proxy) {
                       return C::Shape(C::ShapeKind::Capsule, kWhite).Frame(std::max(proxy.GetSize().width * played, 4.0), 4.0);
                   })})
        .Frame(Runtime::FrameOptions{.height = 4.0});
}

// Lumen's own button: white with black content, as its selection.
struct WhiteButton {
    std::string id, title, symbol;
    std::function<void()> action;
    State<bool> pressed = false;
    Element body() const {
        C::ControlOverlay text;
        text.text = title, text.pointSize = 13.0, text.medium = true, text.color = kBlack;
        return HStack({.spacing = 6.0}, C::SymbolImage(symbol, 13.0, Symbol::MediumMediumScalars, kBlack), C::TextLine(std::move(text)).FixedSize(true, false))
            .Padding(Runtime::EdgeInsets{0.0, 16.0, 0.0, 16.0})
            .Frame(std::nullopt, 36.0)
            .Background(C::Shape(C::ShapeKind::Capsule, White(*pressed ? 0.75 : 1.0)))
            .Overlay(C::TapArea(action, [pressed = pressed](bool down) { pressed.Set(down); }));
    }
    bool operator==(const WhiteButton& other) const { return id == other.id && title == other.title && symbol == other.symbol; }
};

Element OpenButton(const StartModel& model) {
    return C::ActionButton("Open\xE2\x80\xA6", "folder"_symbol, model.choose).ButtonStyle(GlassStyle).ButtonBorderShape(Capsule).ControlSize(ExtraLarge);
}

Element LibraryButton(const StartModel& model) {
    return C::ActionButton("Library", "books.vertical"_symbol, model.library).ButtonStyle(GlassStyle).ButtonBorderShape(Capsule).ControlSize(ExtraLarge);
}

Element Buttons(const StartModel& model) {
    const StartFilm& film = model.films[model.selected];
    const bool begun = ResumeAt(film.seen) > 0.0, opening = model.opening == film.key;
    WhiteButton play{film.key, begun ? "Continue" : "Play", "play.fill"_symbol, [open = model.open, key = film.key] { open(key); }};
    if (opening) play.title = "Opening\xE2\x80\xA6", play.symbol = "xmark"_symbol, play.action = model.giveUp;
    return HStack({.spacing = 12.0}, std::move(play), OpenButton(model), LibraryButton(model));
}

// A film's card: its picture, how much was played, a white edge while the pointer is on it or it is the one chosen.
struct Card {
    StartFilm film;
    double radius = 14.0;
    bool chosen = false;
    std::function<void()> action;
    State<bool> over = false;
    Element body() const {
        C::ControlOverlay edge;
        edge.color = kWhite, edge.cornerRadius = radius, edge.continuous = true, edge.ring = 2.0;
        std::vector<Element> parts{FilmPicture(film, false, radius)};
        if (const double played = PartPlayed(film.seen); played > 0.0) parts.push_back(ProgressLine(played).Padding(10.0));
        parts.push_back(C::Shape(C::ShapeKind::RoundedRectangle, edge).Opacity(*over || chosen ? 1.0 : 0.0));
        return ZStack(Runtime::Alignment{Center, Bottom}, std::move(parts))
            .AspectRatio(kRatio, Runtime::ContentMode::Fit)
            .Overlay(C::TapArea(action, {}, [over = over](bool now) {
                if (*over != now) Runtime::WithAnimation(Runtime::Animation::EaseInOut(0.15), [&] { over.Set(now); });
            }));
    }
    bool operator==(const Card& other) const { return film == other.film && chosen == other.chosen && radius == other.radius; }
};

// Black that comes in under what is written over a picture: from a third down to the bottom, and a little at the title bar.
std::shared_ptr<const Image> Scrim() {
    static const std::shared_ptr<const Image> made = [] {
        constexpr int kSteps = 256;
        Image scrim = Image::Make(1, kSteps);
        for (int i = 0; i < kSteps; ++i) {
            const double y = (i + 0.5) / kSteps;
            scrim.rgba[static_cast<std::size_t>(i) * 4 + 3] =
                static_cast<float>(std::max(std::pow(std::max(0.0, (y - 0.35) / 0.65), 1.3) * 0.88, std::max(0.0, 1.0 - y / 0.18) * 0.35));
        }
        return std::make_shared<const Image>(std::move(scrim));
    }();
    return made;
}

Element Titles(const StartModel& model, Runtime::HorizontalAlignment alignment, double size, double bar) {
    const StartFilm& film = model.films[model.selected];
    std::vector<Element> lines{Line(film.seen.title, size, 1.0, true)};
    if (const std::string time = TimeText(film.seen); !time.empty()) lines.push_back(Line(time, 15.0, 0.75));
    if (const double played = PartPlayed(film.seen); played > 0.0) lines.push_back(ProgressLine(played).Frame(bar, std::nullopt).Padding(Runtime::EdgeInsets{6.0, 0.0, 0.0, 0.0}));
    if (model.refused == film.key) lines.push_back(Line(model.why, 13.0, 0.75));
    // Another film's words are other words: they do not grow out of the last one's.
    return VStack({alignment, 6.0}, std::move(lines)).Id("words " + film.key);
}

Element StageBody(const StartModel& model) {
    constexpr double kThumb = 172.0, kGap = 16.0, kWords = 420.0;
    const std::size_t shown = std::min(model.films.size(), kRoom);
    std::vector<Element> layers{Filled(kBlack)};
    for (std::size_t i = 0; i < shown; ++i)
        layers.push_back(FilmPicture(model.films[i], true, 0.0)
                             .AspectRatio(kRatio, Runtime::ContentMode::Fill)
                             .Frame(model.body.width, model.body.height)
                             .Clipped()
                             .Opacity(i == model.selected ? 1.0 : 0.0)
                             .Id("scene " + model.films[i].key));
    layers.push_back(Shown(Scrim(), "scrim"));
    std::vector<Element> foot{VStack({Leading, 22.0}, Titles(model, Leading, 44.0, 320.0), Buttons(model)).LayoutPriority(1.0)};
    // The others that fit beside the words, as they were played.
    const auto room = static_cast<std::size_t>(std::clamp((model.body.width - 2.0 * kMargin - kWords + kGap) / (kThumb + kGap), 0.0, 4.0));
    std::vector<Element> others;
    for (std::size_t i = 0; i < shown && others.size() < room; ++i) {
        if (i == model.selected) continue;
        const StartFilm& film = model.films[i];
        others.push_back(VStack({Leading, 8.0}, Card{film, 12.0, false, [open = model.open, key = film.key] { open(key); }}, Line(film.seen.title, 13.0, 0.95, false, true))
                             .Frame(kThumb, std::nullopt, {Leading, Center})
                             .Id("other " + film.key));
    }
    if (!others.empty()) foot.push_back(Spacer(24.0)), foot.push_back(HStack({Bottom, kGap}, std::move(others)));
    layers.push_back(HStack({Bottom, 0.0}, std::move(foot)).Padding(Runtime::EdgeInsets{0.0, kMargin, kMargin, kMargin}));
    return ZStack(Runtime::Alignment{Leading, Bottom}, std::move(layers)).Frame(model.body.width, model.body.height, {Leading, Bottom});
}

Element ShelfBody(const StartModel& model) {
    std::vector<Element> cells;
    for (std::size_t i = 0; i < model.films.size(); ++i) {
        const StartFilm& film = model.films[i];
        std::vector<Element> lines{Card{film, 14.0, model.keyboard && i == model.selected, [open = model.open, key = film.key] { open(key); }},
                                   Line(film.seen.title, 15.0, 1.0, false, true).Padding(Runtime::EdgeInsets{6.0, 0.0, 0.0, 0.0}), Line(model.opening == film.key ? "Opening\xE2\x80\xA6" : model.refused == film.key ? model.why : TimeText(film.seen), 13.0, 0.6)};
        cells.push_back(VStack({Leading, 4.0}, std::move(lines)).Id("film " + film.key));
    }
    Runtime::GridItem column = Runtime::GridItem::Adaptive(kShelfCard);
    column.spacing = kShelfGap;
    std::vector<Runtime::GridSection> sections(1);
    sections[0].cells = std::move(cells);
    Runtime::LazyVGridOptions grid;
    grid.columns = {column}, grid.alignment = Leading, grid.spacing = 24.0;
    C::ScrollContainerOptions scrolls;
    scrolls.margins = {4.0, kMargin, kMargin, kMargin}, scrolls.model = model.scroll;
    return ZStack({}, {Filled({0.07f, 0.07f, 0.075f, 1.0f}),
                       VStack({Leading, 20.0},
                              HStack({}, Line("Continue Watching", 28.0, 1.0, true).LayoutPriority(1.0), Spacer(), HStack({.spacing = 12.0}, LibraryButton(model), OpenButton(model)).LayoutPriority(2.0)).Padding(Runtime::EdgeInsets{model.top + 16.0, kMargin, 0.0, kMargin}),
                              C::ScrollContainer{scrolls, Runtime::LazyVGrid(std::move(grid), std::move(sections))})})
        .Frame(model.body.width, model.body.height);
}

Element LightBody(const StartModel& model) {
    const std::size_t shown = std::min(model.films.size(), kRoom);
    // The film in the middle takes half the window; the words and the buttons keep their room under it.
    const double width = std::max(200.0, std::min(model.body.width * 0.5, (model.body.height - model.top - 270.0) * kRatio)), side = width * 0.6;
    constexpr double kApart = 60.0;   // between the middle film and its neighbours
    std::vector<Element> layers{Filled(kBlack)};
    for (std::size_t i = 0; i < shown; ++i)
        if (const StartFilm& film = model.films[i]; film.large && film.large->glow)
            layers.push_back(Shown(film.large->glow, "glow " + film.largeKey).Opacity(i == model.selected ? 1.0 : 0.0).Id("glow " + film.key));
    std::vector<std::size_t> order(shown);
    for (std::size_t i = 0; i < shown; ++i) order[i] = i;
    const auto away = [&](std::size_t i) { return static_cast<double>(i) - static_cast<double>(model.selected); };
    std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) { return std::abs(away(a)) > std::abs(away(b)); });
    std::vector<Element> cards;
    for (const std::size_t i : order) {
        const double d = away(i), k = std::clamp(d, -1.0, 1.0);
        const double w = d == 0.0 ? width : side;
        const auto action = [open = model.open, select = model.select, key = model.films[i].key, here = d == 0.0] { here ? open(key) : select(key); };
        cards.push_back(FilmPicture(model.films[i], true, 18.0)
                            .Overlay(Filled(kBlack, 18.0).Opacity(d == 0.0 ? 0.0 : 0.55))
                            .Overlay(C::TapArea(action))
                            .Frame(w, w / kRatio)
                            .Offset(k * (width * 0.5 + kApart + side * 0.5) + (d - k) * side, 0.0)
                            .Opacity(std::abs(d) <= 1.0 ? 1.0 : 0.0)
                            .Id("card " + model.films[i].key));
    }
    layers.push_back(VStack({Center, 26.0}, ZStack({}, std::move(cards)).Frame(model.body.width, width / kRatio),
                            VStack({Center, 24.0}, Titles(model, Center, 32.0, 240.0).Padding(Runtime::EdgeInsets{0.0, kMargin, 0.0, kMargin}), Buttons(model)))
                         .Padding(Runtime::EdgeInsets{model.top, 0.0, 0.0, 0.0})
                         .Id("front"));   // the lights before it come and go
    return ZStack({}, std::move(layers)).Frame(model.body.width, model.body.height);
}

Element EmptyBody(const StartModel& model) {
    return ZStack({}, {Filled(kBlack), VStack({Center, 24.0}, VStack({Center, 8.0}, Line("Lumen", 44.0, 1.0, true), Line("Open a film, or drop one here.", 15.0, 0.7)),
                                              HStack({.spacing = 12.0}, WhiteButton{"open", "Open\xE2\x80\xA6", "folder"_symbol, model.choose}, LibraryButton(model)))})
        .Frame(model.body.width, model.body.height);
}

struct StartView {
    std::shared_ptr<StartModel> model;
    State<int> revision = 0;
    Element body() const {
        model->changed = [revision = revision] { revision.Set(*revision + 1); };
        (void)*revision;
        if (model->films.empty()) return EmptyBody(*model);
        switch (model->layout) {
        case StartLayout::Stage: return StageBody(*model);
        case StartLayout::Shelf: return ShelfBody(*model);
        case StartLayout::Light: return LightBody(*model);
        }
        return EmptyBody(*model);
    }
    bool operator==(const StartView& other) const { return model == other.model; }
};

} // namespace

StartScreen::StartScreen(std::filesystem::path assets, Actions actions)
    : assets_(std::move(assets)), actions_(std::move(actions)), model_(std::make_shared<StartModel>()), stills_(std::make_unique<Stills>(actions_.redraw)), fetched_(std::make_unique<Stills>(actions_.redraw)) {
    model_->open = [this](const std::string& key) { Open(key); };
    model_->select = [this](const std::string& key) { Select(static_cast<std::size_t>(std::ranges::find(model_->films, key, &StartFilm::key) - model_->films.begin())); };
    model_->giveUp = [this] { GiveUp(); };
    model_->choose = actions_.choose, model_->library = actions_.library;
    view_ = std::make_unique<Components::HostingView>(StartView{model_});
}

StartScreen::~StartScreen() = default;

void StartScreen::Show(std::vector<Seen> films) {
    model_->films.clear();
    for (Seen& film : films) {
        std::string key = film.Key();
        model_->films.push_back({std::move(film), std::move(key), {}, {}, {}, {}});
    }
    model_->selected = 0, model_->keyboard = false;
    model_->scroll->SetOffset(0.0);
    Changed();
}

void StartScreen::Open(const std::string& key) {
    const auto film = std::ranges::find(model_->films, key, &StartFilm::key);
    if (film == model_->films.end() || model_->opening == key) return;
    if (film->seen.from) {
        // It may take a while: it is the one shown meanwhile, and says so.
        model_->opening = key, model_->refused.clear();
        Select(static_cast<std::size_t>(film - model_->films.begin()));
        Changed();
    }
    actions_.open(film->seen);
    actions_.redraw();
}

void StartScreen::Refused(std::string why) {
    const std::string which = std::exchange(model_->opening, {});
    if (which.empty()) return;
    if (!why.empty()) model_->refused = which, model_->why = std::move(why);
    Changed();
}

void StartScreen::GiveUp() {
    model_->refused.clear();
    if (std::exchange(model_->opening, {}).empty()) return;
    actions_.giveUp();
    Changed();
}

void StartScreen::SetTitleBar(double height) { model_->top = height; }

void StartScreen::Changed() {
    if (model_->changed) model_->changed();
}

void StartScreen::Select(std::size_t index) {
    if (index >= model_->films.size() || index == model_->selected) return;
    movesUntil_ = Now() + kMotionLasts;
    Runtime::WithAnimation(kMotion, [&] {
        model_->selected = index;
        Changed();
    });
    actions_.redraw();
}

// A film's small still, and the chosen one's large: about as wide as it is shown, in steps so that a window's resizing does not ask again.
void StartScreen::AskStills(Size body, double scale) {
    constexpr int kSmall = 480, kSteps[] = {960, 1280, 1920, 2560};
    constexpr double kUnplayed = 0.1;   // a film not begun shows this part of it: its first pictures are often black
    const double wanted = body.width * scale * (model_->layout == StartLayout::Light ? 0.5 : 1.0);
    const int* const step = std::ranges::find_if(kSteps, [&](int width) { return width >= wanted; });
    const int width = step != std::end(kSteps) ? *step : kSteps[std::size(kSteps) - 1];
    bool changed = false;
    for (std::size_t i = 0; i < model_->films.size(); ++i) {
        StartFilm& film = model_->films[i];
        const double at = ResumeAt(film.seen) > 0.0 ? film.seen.position : film.seen.duration * kUnplayed;
        // An add-on's film has the picture it is told with, whatever its place in it.
        const Photon::Film* const from = film.seen.from ? &*film.seen.from : nullptr;
        const std::string art = from == nullptr ? std::string() : !from->backdrop.empty() ? from->backdrop : !from->still.empty() ? from->still : from->poster;
        if (from != nullptr && art.empty()) {
            if (!film.small) film.small = std::make_shared<const Still>(), changed = true;
            continue;
        }
        Stills& stills = from != nullptr ? *fetched_ : *stills_;
        const auto request = [&](int across, bool glow) {
            if (from != nullptr) return StillRequest{std::to_string(across) + (glow ? "g " : " ") + art, {}, 0.0, across, across * 9 / 16, glow, 0.0, [art](std::stop_token stop) { return Photon::FetchPicture(art, std::move(stop)); }};
            return StillRequest{std::to_string(across) + (glow ? "g " : " ") + std::to_string(at) + " " + film.seen.path, PathOf(film.seen.path), at, across, across * 9 / 16, glow, 0.0};
        };
        if (film.smallKey.empty()) {
            StillRequest small = request(kSmall, false);
            film.smallKey = small.key;
            stills.Ask(std::move(small));
        }
        if (!film.small && (film.small = stills.Find(film.smallKey))) changed = true;
        if (i == model_->selected && model_->layout != StartLayout::Shelf) {
            StillRequest large = request(width, model_->layout == StartLayout::Light);
            if (film.largeKey != large.key) {
                film.largeKey = large.key, film.large.reset();
                std::erase(large_, large.key);
                large_.push_back(large.key);
                stills.Ask(std::move(large), true);
            }
        }
        if (!film.large && !film.largeKey.empty() && (film.large = stills.Find(film.largeKey))) changed = true;
    }
    // The chosen film's and the one's before it are kept large, no more.
    while (large_.size() > 2) {
        for (StartFilm& film : model_->films)
            if (film.largeKey == large_.front()) film.largeKey.clear(), film.large.reset(), changed = true;
        stills_->Forget(large_.front()), fetched_->Forget(large_.front());
        large_.erase(large_.begin());
    }
    // A film whose file is gone is not shown; the library keeps it, for a disk that comes back.
    const std::size_t before = model_->films.size();
    for (std::size_t i = model_->films.size(); i-- > 0;)
        if (!model_->films[i].seen.from && model_->films[i].small && model_->films[i].small->missing) {
            model_->films.erase(model_->films.begin() + static_cast<std::ptrdiff_t>(i));
            if (i < model_->selected) --model_->selected;
        }
    if (model_->selected >= model_->films.size()) model_->selected = 0;
    if (!changed && before == model_->films.size()) return;
    // A still that comes while the films move goes along with them: a change without an animation would end theirs.
    if (Now() < movesUntil_) Runtime::WithAnimation(kMotion, [&] { Changed(); });
    else Changed();
}

Render::Layer* StartScreen::Update(const Stage& stage, StartLayout layout, std::string* error) {
    const auto font = Asset::SystemFont(assets_);
    if (!measure_) measure_ = Components::MakeSystemLabelMeasure(font, error, assets_);
    if (!measure_) return nullptr;
    if (!made_ && !view_->PrepareLayers(stage.renderer.Context(), font, assets_, error)) return nullptr;
    made_ = true;
    if (model_->layout != layout || model_->body.width != stage.body.width || model_->body.height != stage.body.height) {
        model_->layout = layout, model_->body = stage.body;
        Changed();
    }
    AskStills(stage.body, stage.scale);
    view_->Layout(stage.body, {Appearance::Dark, true, stage.scale, measure_});
    view_->UpdateLayers(stage.renderer.Layers(), stage.body, stage.scale, stage.now);
    return &view_->Root();
}

void StartScreen::Release() { view_->ReleaseLayers(), made_ = false; }

bool StartScreen::Pointer(Runtime::PointerPhase phase, const Platform::PointerEvent& event) { return view_->OnPointer(phase, event.position, event.clicks, event.modifiers); }

void StartScreen::Scroll(const Platform::ScrollEvent& event) { view_->OnScroll(event, Now()); }

bool StartScreen::Key(Runtime::Key key, Runtime::KeyPhase phase) {
    if (phase == Runtime::KeyPhase::Up || model_->films.empty()) return false;
    const bool shelf = model_->layout == StartLayout::Shelf;
    const std::size_t count = shelf ? model_->films.size() : std::min(model_->films.size(), kRoom);
    const std::size_t columns = shelf ? ShelfColumns(model_->body.width - 2.0 * kMargin) : 1;
    std::size_t to = model_->selected;
    if (key == Runtime::Key::Return || key == Runtime::Key::Space) return Open(std::string(model_->films[model_->selected].key)), true;
    if (key == Runtime::Key::Escape && !model_->opening.empty()) return GiveUp(), true;
    if (key == Runtime::Key::Left) to = to > 0 ? to - 1 : to;
    else if (key == Runtime::Key::Right) to = std::min(to + 1, count - 1);
    else if (key == Runtime::Key::Up && shelf) to = to >= columns ? to - columns : to;
    else if (key == Runtime::Key::Down && shelf) to = to + columns < count ? to + columns : to;
    else return false;
    // The first arrow on the shelf only marks where one is.
    if (shelf && !std::exchange(model_->keyboard, true)) {
        Changed();
        return actions_.redraw(), true;
    }
    Select(to);
    if (shelf) Reveal();
    return true;
}

// The shelf scrolled as little as shows the whole of the film chosen.
void StartScreen::Reveal() {
    const std::map<std::string, Rect> frames = view_->Frames();
    const auto chosen = frames.find("film " + model_->films[model_->selected].key), first = frames.find("film " + model_->films.front().key);
    if (chosen == frames.end() || first == frames.end()) return;
    const double top = chosen->second.y - first->second.y, bottom = chosen->second.y + chosen->second.height + kMargin - model_->body.height;
    model_->scroll->SetOffset(std::clamp(model_->scroll->Offset(), std::min(bottom, top), top));
}

bool StartScreen::Moving() const { return view_->NeedsFrame(); }

std::optional<double> StartScreen::Wake() const { return view_->NextBlink(); }

} // namespace Lumen

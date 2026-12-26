#include "PostPlay.h"

#include "Controls/Look.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Symbol/Name.h>
#include <Glassier/UI.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace Lumen {

using namespace Glassier;
namespace C = Glassier::Components;
using namespace Glassier::UI;
using Phase = Runtime::PointerPhase;
using Runtime::Element;
using Runtime::State;

namespace {

constexpr double kMargin = 40.0, kBottom = 32.0, kBlock = 230.0, kButtonHeight = 40.0, kGlyph = 24.0, kRingWidth = 2.0;
constexpr Size kLogo{294.0, 88.0};
constexpr Color kWhite{1.0f, 1.0f, 1.0f, 1.0f}, kBlack{0.0f, 0.0f, 0.0f, 1.0f};

C::ControlOverlay Words(std::string text, double size, const Color& color, bool bold = false) {
    C::ControlOverlay look;
    look.text = std::move(text), look.pointSize = size, look.color = color, look.bold = bold;
    return look;
}

Element Shown(const std::shared_ptr<const Image>& picture, std::string key) {
    C::ControlOverlay look;
    look.picture = picture, look.pictureKey = std::move(key);
    return C::Picture(std::move(look));
}

// The page's two black gradients as one picture: up from the bottom's leading end, under the words, and at the top's.
std::shared_ptr<const Image> Shade() {
    static const std::shared_ptr<const Image> made = [] {
        constexpr int kWidth = 320, kHeight = 180;
        // Clear at `to`, and past it.
        const auto dark = [](Point at, Point from, Point to, double alpha) {
            const double x = to.x - from.x, y = to.y - from.y;
            return alpha * (1.0 - std::clamp(((at.x - from.x) * x + (at.y - from.y) * y) / (x * x + y * y), 0.0, 1.0));
        };
        Image shade = Image::Make(kWidth, kHeight);
        for (int j = 0; j < kHeight; ++j)
            for (int i = 0; i < kWidth; ++i) {
                const Point at{(i + 0.5) / kWidth, (j + 0.5) / kHeight};
                const double clear = (1.0 - dark(at, {0.0, 1.0}, {0.3, 0.6}, 0.6)) * (1.0 - dark(at, {0.0, 0.0}, {0.05, 0.15}, 0.4));
                shade.rgba[static_cast<std::size_t>(j * kWidth + i) * 4 + 3] = static_cast<float>(1.0 - clear);
            }
        return std::make_shared<const Image>(std::move(shade));
    }();
    return made;
}

// The countdown: it begins at the bottom, and opens there clockwise.
std::shared_ptr<const Image> Ring(double left, double scale) {
    const int side = static_cast<int>(std::lround((kGlyph + kRingWidth) * scale));
    Image ring = Image::Make(side, side);
    const double middle = side * 0.5, radius = kGlyph * 0.5 * scale, half = kRingWidth * 0.5 * scale;
    for (int j = 0; j < side; ++j)
        for (int i = 0; i < side; ++i) {
            const double x = i + 0.5 - middle, y = j + 0.5 - middle;
            double turn = std::atan2(x, y);   // from the bottom, counterclockwise
            if (turn < 0.0) turn += 2.0 * std::numbers::pi;
            const double across = std::clamp(half + 0.5 - std::abs(std::hypot(x, y) - radius), 0.0, 1.0);
            const double along = left >= 1.0 ? 1.0 : std::clamp((left * 2.0 * std::numbers::pi - turn) * radius + 0.5, 0.0, 1.0);
            ring.rgba[static_cast<std::size_t>(j * side + i) * 4 + 3] = static_cast<float>(across * along);
        }
    return std::make_shared<const Image>(std::move(ring));
}

struct PlayNext {
    std::string title;
    std::optional<double> left;
    double scale = 1.0;
    std::function<void()> action;
    State<bool> pressed = false;
    Element body() const {
        C::ControlOverlay fill;
        fill.color = {1.0f, 1.0f, 1.0f, *pressed ? 0.9f : 1.0f}, fill.cornerRadius = 6.0, fill.continuous = true;
        Element glyph = C::SymbolImage("play.fill"_symbol, left ? 14.0 : 24.0, Symbol::MediumRegularScalars, kBlack).Frame(kGlyph, kGlyph);
        if (left)
            glyph = std::move(glyph).Overlay(Shown(Ring(*left, scale), "ring " + std::to_string(std::lround(*left * PostPlay::kSteps)) + " " + std::to_string(scale))
                                                 .Frame(kGlyph + kRingWidth, kGlyph + kRingWidth));
        return HStack({.spacing = 10.0}, std::move(glyph), C::TextLine(Words(title, 15.0, kBlack)))
            .Frame(kBlock, kButtonHeight)
            .Background(C::Shape(C::ShapeKind::RoundedRectangle, std::move(fill)))
            .Overlay(C::TapArea(action, [pressed = pressed](bool down) { pressed.Set(down); }));
    }
    bool operator==(const PlayNext& other) const { return title == other.title && left == other.left && scale == other.scale; }
};

struct Page {
    std::shared_ptr<OfferModel> model;
    State<int> revision = 0;
    Element body() const {
        model->pageChanged = [revision = revision] { revision.Set(*revision + 1); };
        (void)*revision;
        const Offer& offer = model->offer;
        const double width = offer.across, height = offer.down;
        std::vector<Element> layers{C::Shape(C::ShapeKind::Rectangle, kBlack).Frame(width, height)};
        if (offer.backdrop)
            layers.push_back(Shown(offer.backdrop, "backdrop").AspectRatio(static_cast<double>(offer.backdrop->width) / offer.backdrop->height, Runtime::ContentMode::Fill).Frame(width, height).Clipped());
        layers.push_back(Shown(Shade(), "shade").Frame(width, height));
        std::vector<Element> words{C::TextBlock(Words(offer.title.empty() ? offer.episode : offer.title, 15.0, kWhite, true), {.limit = 3, .widest = kBlock})};
        if (!offer.title.empty() && !offer.episode.empty()) words.push_back(C::TextLine(Words(offer.episode, 11.0, {1.0f, 1.0f, 1.0f, 0.65f})));
        if (offer.refused && !offer.note.empty()) words.push_back(C::TextBlock(Words(offer.note, 12.0, {1.0f, 1.0f, 1.0f, 0.8f}), {.limit = 3, .widest = kBlock}));
        const std::string title = offer.opening ? "Opening\xE2\x80\xA6" : offer.refused ? "Try Again" : "Play Next Episode";
        layers.push_back(VStack({Leading, 10.0}, VStack({Leading, 8.0}, std::move(words)), PlayNext{title, offer.left, offer.scale, model->play})
                             .Padding(Runtime::EdgeInsets{0.0, kMargin, kBottom, 0.0})
                             .Frame(width, height, {Leading, Bottom}));
        // Not where it would lie over the words.
        if (offer.logo && width >= kMargin + kBlock + kLogo.width + 60.0) {
            const bool tall = height > width;
            const double k = std::min(kLogo.width / offer.logo->width, kLogo.height / offer.logo->height);
            layers.push_back(Shown(offer.logo, "logo")
                                 .Frame(offer.logo->width * k, offer.logo->height * k)
                                 .Padding(Runtime::EdgeInsets{0.0, 0.0, tall ? (height - width) * 0.5 + 10.0 : 60.0, tall ? 10.0 : 44.0})
                                 .Frame(width, height, {Trailing, Bottom}));
        }
        return ZStack(Runtime::Alignment{Leading, Top}, std::move(layers)).Frame(width, height);
    }
    bool operator==(const Page& other) const { return model == other.model; }
};

} // namespace

PostPlay::PostPlay(std::filesystem::path assets, std::shared_ptr<OfferModel> model)
    : assets_(std::move(assets)), model_(std::move(model)), view_(std::make_unique<C::HostingView>(Page{model_})) {}

bool PostPlay::Update(const Stage& stage, bool on, std::vector<Render::Layer*>& order, std::string* error) {
    on_ = on;
    shrunk_.To(on ? 1.0 : 0.0, stage.now);
    if (!on && !shrunk_.Moving(stage.now)) return Release(), true;
    const auto font = Asset::SystemFont(assets_);
    if (!measure_) measure_ = C::MakeSystemLabelMeasure(font, error, assets_);
    if (!measure_ || (!made_ && !view_->PrepareLayers(stage.renderer.Context(), font, assets_, error))) return false;
    made_ = true;
    view_->Layout(stage.body, {kOverFilm, true, stage.scale, measure_});
    view_->UpdateLayers(stage.renderer.Layers(), stage.body, stage.scale, stage.now);
    order.push_back(&view_->Root());
    return true;
}

void PostPlay::Release() {
    if (made_) view_->ReleaseLayers();
    made_ = false;
}

bool PostPlay::Moving() const { return made_ && (shrunk_.Moving(Now()) || view_->NeedsFrame() || !on_); }

Rect PostPlay::Film(const Rect& full, Size body, double now) const {
    const double part = shrunk_.Value(now), width = body.width * 0.25;
    if (part <= 0.0 || full.width <= 0.0) return full;
    const Rect corner{body.width * 0.75 - 40.0, 60.0, width, width * full.height / full.width};
    return {std::lerp(full.x, corner.x, part), std::lerp(full.y, corner.y, part), std::lerp(full.width, corner.width, part), std::lerp(full.height, corner.height, part)};
}

void PostPlay::Pointer(Phase phase, Point at, const Rect* film) {
    if (!made_ || !on_) return;
    const bool over = film != nullptr && at.x >= film->x && at.x < film->x + film->width && at.y >= film->y && at.y < film->y + film->height;
    if (phase == Phase::Down) pressed_ = over;
    if (phase == Phase::Up && std::exchange(pressed_, false) && over) return model_->putAway();
    if (phase == Phase::Cancel) pressed_ = false;
    view_->OnPointer(phase, at);
}

} // namespace Lumen

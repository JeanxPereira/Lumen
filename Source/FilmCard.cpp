#include "FilmCard.h"

#include "Controls/Look.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/UI.h>

#include <algorithm>
#include <utility>

namespace Lumen {

using namespace Glassier;
namespace C = Glassier::Components;
using Phase = Runtime::PointerPhase;

namespace {

constexpr double kEdge = 16.0;

struct Button {
    std::string title;
    bool main = false;
    double width = 0.0;
    std::function<void()> action;
    Runtime::State<bool> pressed = false, pointed = false;
    Runtime::Element body() const {
        const float light = main ? (*pressed ? 0.75f : 1.0f) : *pressed ? 0.3f : *pointed ? 0.22f : 0.14f;
        C::ControlOverlay look;
        look.text = title, look.pointSize = 13.0, look.bold = true, look.color = main ? kSelection.content : kSelection.fill;
        return C::TextLine(std::move(look))
            .Frame(width, 28.0)
            .Background(C::Shape(C::ShapeKind::Capsule, Color{1.0f, 1.0f, 1.0f, light}))
            .Overlay(C::TapArea(action, [pressed = pressed](bool down) { pressed.Set(down); }, [pointed = pointed](bool in) { pointed.Set(in); }));
    }
    bool operator==(const Button& other) const { return title == other.title && main == other.main && width == other.width; }
};

} // namespace

Runtime::Element CardButton(std::string title, bool main, double width, std::function<void()> action) { return Button{std::move(title), main, width, std::move(action)}; }

FilmCard::FilmCard(std::filesystem::path assets, Runtime::Element view, std::function<Size(Size)> size) : assets_(std::move(assets)) {
    view_ = std::make_unique<C::HostingView>(std::move(view), [this, size = std::move(size)](Size body) {
        const Size its = size(body);
        return frame_ = Rect{body.width - its.width - kEdge, std::max(body.height - bottom_ - its.height, 0.0), its.width, its.height};
    });
}

bool FilmCard::Update(const Stage& stage, bool shown, double bottom, std::vector<Render::Layer*>& order, std::string* error) {
    on_ = shown;
    shown_.To(shown ? 1.0 : 0.0, stage.now);
    const double opacity = shown_.Value(stage.now);
    if (!shown && opacity <= 0.0) return Release(), true;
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

void FilmCard::Release() {
    if (made_) view_->ReleaseLayers();
    made_ = false;
}

bool FilmCard::Moving() const { return made_ && (shown_.Moving(Now()) || view_->NeedsFrame() || !on_); }

bool FilmCard::Pointer(Phase phase, Point at) {
    if (!made_ || !on_) {
        const bool ends = phase == Phase::Up || phase == Phase::Cancel;
        return ends ? std::exchange(taken_, false) : taken_ && phase == Phase::Drag;
    }
    if (phase == Phase::Down) taken_ = at.x >= frame_.x && at.x < frame_.x + frame_.width && at.y >= frame_.y && at.y < frame_.y + frame_.height;
    const bool its = taken_ && (phase == Phase::Down || phase == Phase::Drag || phase == Phase::Up || phase == Phase::Cancel);
    if (phase == Phase::Up || phase == Phase::Cancel) taken_ = false;
    view_->OnPointer(phase, at);
    return its;
}

} // namespace Lumen

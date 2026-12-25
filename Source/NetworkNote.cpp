#include "NetworkNote.h"

#include <Glassier/Asset/Catalog.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/UI.h>

#include <functional>
#include <utility>
#include <vector>

namespace Lumen {

using namespace Glassier;
namespace C = Glassier::Components;
using namespace Glassier::UI;

struct NetworkNote::Model {
    Kind kind = Kind::None;
    std::string why;
    Size body;
    std::shared_ptr<const C::SpinnerArt> art;
    std::function<void()> changed;
};

namespace {

constexpr double kTold = 0.4;   // seconds a wait lasts before it is told

Runtime::Element Line(std::string text, double size, double opacity, bool bold) {
    C::ControlOverlay look;
    look.text = std::move(text), look.pointSize = size, look.color = {1.0f, 1.0f, 1.0f, static_cast<float>(opacity)}, look.bold = bold;
    return C::TextLine(std::move(look));
}

} // namespace

NetworkNote::NetworkNote(std::filesystem::path assets) : assets_(std::move(assets)), model_(std::make_shared<Model>()) {
    struct View {
        std::shared_ptr<Model> model;
        Runtime::State<int> revision = 0;
        Runtime::Element body() const {
            model->changed = [revision = revision] { revision.Set(*revision + 1); };
            (void)*revision;
            constexpr Runtime::Alignment centre{Runtime::HorizontalAlignment::Center, Runtime::VerticalAlignment::Center};
            Runtime::Element shown = Runtime::Spacer(0.0);
            if (model->kind == Kind::Waiting) shown = C::Spinner(model->art);
            if (model->kind == Kind::Lost) {
                C::ControlOverlay back;
                back.color = {0.0f, 0.0f, 0.0f, 0.7f}, back.cornerRadius = 14.0, back.continuous = true;
                shown = Runtime::VStack({.spacing = 4.0}, Line(model->why, 15.0, 1.0, true), Line("Press Play to try again.", 13.0, 0.7, false))
                            .Padding(Runtime::EdgeInsets{14.0, 20.0, 14.0, 20.0})
                            .Background(C::Shape(C::ShapeKind::RoundedRectangle, back));
            }
            // Above the middle, where both styles of controls have their own.
            return std::move(shown).Padding(Runtime::EdgeInsets{0.0, 0.0, model->body.height * 0.4, 0.0}).Frame(model->body.width, model->body.height, centre);
        }
        bool operator==(const View& other) const { return model == other.model; }
    };
    view_ = std::make_unique<C::HostingView>(View{model_});
}

NetworkNote::~NetworkNote() = default;

NetworkNote::Kind NetworkNote::KindOf(const Media& media) {
    if (!media.Lost().empty()) return Kind::Lost;
    return media.Waiting() >= kTold ? Kind::Waiting : Kind::None;
}

bool NetworkNote::Update(const Stage& stage, const Media& media, std::vector<Render::Layer*>& order, std::string* error) {
    shown_ = KindOf(media);
    if (shown_ == Kind::None) return true;
    const auto font = Asset::SystemFont(assets_);
    if (!measure_) measure_ = C::MakeSystemLabelMeasure(font, error, assets_);
    if (!measure_) return false;
    if (!model_->art) {
        const Asset::Catalog* const light = Asset::SharedCatalog(Asset::AquaCatalog(assets_), error);
        const Asset::Catalog* const dark = Asset::SharedCatalog(Asset::DarkAquaCatalog(assets_), error);
        if (light == nullptr || dark == nullptr || !(model_->art = C::LoadSpinnerArt(*light, *dark, error))) return false;
    }
    if (!made_ && !view_->PrepareLayers(stage.renderer.Context(), font, assets_, error)) return false;
    made_ = true;
    if (std::string why = media.Lost(); shown_ != model_->kind || why != model_->why || stage.body.width != model_->body.width || stage.body.height != model_->body.height) {
        model_->kind = shown_, model_->why = std::move(why), model_->body = stage.body;
        if (model_->changed) model_->changed();
    }
    view_->Layout(stage.body, {Appearance::Dark, true, stage.scale, measure_});
    view_->UpdateLayers(stage.renderer.Layers(), stage.body, stage.scale, stage.now);
    order.push_back(&view_->Root());
    return true;
}

void NetworkNote::Release() {
    if (made_) view_->ReleaseLayers();
    made_ = false, shown_ = Kind::None;
}

} // namespace Lumen

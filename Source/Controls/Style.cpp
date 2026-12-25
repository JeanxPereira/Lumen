#include "Controls/Style.h"

#include <Glassier/Asset/Locations.h>

#include <algorithm>
#include <utility>

namespace Lumen {

using namespace Glassier;

Style::Style(std::shared_ptr<Media> media, std::shared_ptr<Menus> menus, std::filesystem::path assets)
    : media_(std::move(media)), menus_(std::move(menus)), assets_(std::move(assets)),
      targets_([this](int id, Runtime::PointerPhase phase, Point at, bool inside) { Told(id, phase, at, inside); }) {}

std::unique_ptr<Components::ControlLayers> Style::MakeLayers(Platform::WindowRenderer& renderer, std::string* error) const {
    auto layers = std::make_unique<Components::ControlLayers>();
    if (!layers->SetFonts(renderer.Context(), Asset::SystemFont(assets_), assets_, error)) return nullptr;
    return layers;
}

bool Style::Prepare(Platform::WindowRenderer& renderer, std::string* error) {
    if (!measure_) measure_ = Components::MakeSystemLabelMeasure(Asset::SystemFont(assets_), error, assets_);
    if (!layers_) layers_ = MakeLayers(renderer, error);
    return measure_ && layers_;
}

void Style::Release() { layers_.reset(), measure_.reset(); }

double Style::Played() const {
    const double duration = media_->Duration();
    return duration > 0.0 ? std::clamp(media_->Position() / duration, 0.0, 1.0) : 0.0;
}

} // namespace Lumen

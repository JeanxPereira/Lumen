#include "Controls/Menus.h"

#include "Controls/Look.h"
#include "Controls/Ramp.h"

#include <Glassier/Asset/Locations.h>

#include <cstdio>
#include <functional>
#include <utility>

namespace Lumen {

using namespace Glassier;

bool Menus::Prepare(Platform::WindowRenderer& renderer, std::string* error) {
    if (over_) return true;
    const std::filesystem::path font = Asset::SystemFont(assets_);
    measure_ = Components::MakeSystemLabelMeasure(font, error, assets_);
    if (!measure_) return false;
    auto over = std::make_unique<Components::MenuOverlay>();
    if (!over->Prepare(renderer.Context(), font, assets_, error)) return false;
    over_ = std::move(over);
    return true;
}

void Menus::Release() {
    if (over_) over_->Release();
    if (windows_) windows_->Release();
    windows_.reset(), over_.reset(), measure_.reset();
}

void Menus::Ask(Components::MenuRequest request) {
    request.selection = kSelection;
    if ((!request.pressed && !inWindows_) || host_ == nullptr || !measure_) {
        asked_ = std::move(request);
        return;
    }
    if (!windows_) windows_ = std::make_unique<Platform::MenuHost>(*host_, Asset::SystemFont(assets_), assets_);
    std::string failure;
    if (!windows_->Show(std::move(request), *measure_, kOverFilm, [](const std::function<void()>& run) { run(); }, &failure))
        std::fprintf(stderr, "Lumen: the menu did not open: %s\n", failure.c_str());
}

bool Menus::Pointer(Runtime::PointerPhase phase, Point at) {
    if (!over_ || !over_->Open()) return false;
    over_->OnPointer(phase, at, Now());
    return true;
}

bool Menus::Key(Runtime::Key key, Runtime::KeyPhase phase) {
    if (!over_ || !over_->Open()) return false;
    over_->OnKey(key, phase, Now());
    return true;
}

Render::Layer& Menus::Update(Platform::WindowRenderer& renderer, Size body, double scale, double now) {
    if (asked_) over_->Show(*std::exchange(asked_, std::nullopt), *measure_, {0.0, 0.0, body.width, body.height}, kOverFilm, scale, now);
    over_->Step(now);
    over_->Update(renderer.Layers(), body, scale);
    return over_->Root();
}

} // namespace Lumen

#pragma once

// The player's menus: one the pointer asked for opens in windows of its own (Glassier's MenuHost), so it may leave the player's; any other,
// and every one where there is no window, is drawn over the controls.
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/MenuOverlay.h>
#include <Glassier/Platform/MenuHost.h>
#include <Glassier/Platform/WindowHost.h>
#include <Glassier/Platform/WindowRenderer.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace Lumen {

class Menus {
public:
    explicit Menus(std::filesystem::path assets) : assets_(std::move(assets)) {}
    bool Prepare(Glassier::Platform::WindowRenderer& renderer, std::string* error);
    void Release();
    void SetHost(Glassier::Platform::WindowHost* host) { host_ = host; }
    // Every menu in windows of its own, the ones no pointer asked for too (a check).
    void SetInWindows() { inWindows_ = true; }

    void Ask(Glassier::Components::MenuRequest request);
    // Whether one is open or asked for.
    bool Open() const { return asked_ || (over_ && over_->Open()) || InWindows(); }
    // Whether one in windows of its own is open: the rest of the pointer's press goes to it, and the player's window never sees the release.
    bool InWindows() const { return windows_ && windows_->Open(); }
    // An event for the one over the controls; false when there is none, and the event is the controls'.
    bool Pointer(Glassier::Runtime::PointerPhase phase, Glassier::Point at);
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase);

    Glassier::Render::Layer& Update(Glassier::Platform::WindowRenderer& renderer, Glassier::Size body, double scale, Glassier::Appearance appearance, double now);
    bool Moving() const { return asked_ || (over_ && over_->NeedsFrame()); }

private:
    std::filesystem::path assets_;
    std::unique_ptr<Glassier::Components::LabelMeasure> measure_;
    std::unique_ptr<Glassier::Components::MenuOverlay> over_;
    std::unique_ptr<Glassier::Platform::MenuHost> windows_;
    std::optional<Glassier::Components::MenuRequest> asked_;
    Glassier::Platform::WindowHost* host_ = nullptr;
    Glassier::Appearance appearance_ = Glassier::Appearance::Dark;
    bool inWindows_ = false;
};

} // namespace Lumen

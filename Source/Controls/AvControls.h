#pragma once

// AVKit's controls: Glassier's player controls (Components/PlayerControls.h) over the film, moved by the pointer and the keys.
#include "Controls/Ramp.h"
#include "Controls/Style.h"

#include <Glassier/Components/GlassInteraction.h>
#include <Glassier/Components/PlayerControls.h>
#include <Glassier/Material/Glow/GlowTreeLayers.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Lumen {

class AvControls final : public Style {
public:
    using Style::Style;

    bool Update(const Stage& stage, std::vector<Glassier::Render::Layer*>& order, std::string* error) override;
    void Release() override;
    void Pointer(Glassier::Runtime::PointerPhase phase, Glassier::Point at) override;
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase, Glassier::Runtime::KeyModifiers modifiers) override;
    bool Moving() const override;
    std::optional<double> Wake() const override;
    void Hold() override;
    // Lumen's own: AVKit turns the adaptation of its glasses off; with it the regular ones follow the film behind them.
    void SetAdaptive(bool adaptive) { adaptive_ = adaptive; }

private:
    // The first seven in the order of the model's `pressed`. A glass is one where the pointer over it holds the controls up.
    enum Control { SkipBack, Play, SkipForward, FullScreenButton, Mute, Speed, Subtitles, Scrubber, Volume, Glass };
    static constexpr int kButtons = 7;

    void Told(int id, Glassier::Runtime::PointerPhase phase, Glassier::Point at, bool inside) override;
    void Press(Glassier::Point at);
    void Drag(Glassier::Point at);
    void End(bool act);
    // A button's menu, opened at the press; the button stays pressed as long as the menu is open.
    void OpenMenu(Control button, bool pressed);
    void Place();
    std::array<Glassier::Rect, 3> Circles() const { return {layout_.skipBack, layout_.play, layout_.skipForward}; }
    Glassier::Components::PlayerControlsModel Model(double now) const;
    void DrawGlasses(const Stage& stage, const Glassier::Components::PlayerControlsScene& scene);

    Glassier::Components::PlayerControlsVisibility visibility_;
    Glassier::Components::PlayerControlsLayout layout_;
    std::optional<Control> press_;
    bool resume_ = false;   // the film goes on once the scrubber is let go
    Ramp shown_{0.0, Glassier::Components::PlayerControlsFadeDuration, LinearPoints};
    Ramp transport_{1.0, Glassier::Components::PlayerScrubFadeDuration, Glassier::Components::EaseInEaseOutPoints};
    std::vector<Ramp> pressed_{static_cast<std::size_t>(kButtons), Ramp{0.0, Glassier::Components::PlayerPressDuration, Glassier::Components::EaseOutPoints}};
    Glassier::Components::GlassInteraction glass_[3];
    std::unique_ptr<Glassier::Components::ControlLayers> symbols_;
    std::vector<std::unique_ptr<Glassier::Material::Glow::GlowTreeLayers>> glows_;
    bool adaptive_ = false;
    std::vector<float> seen_;   // the luminances the adapted glasses last told
};

} // namespace Lumen

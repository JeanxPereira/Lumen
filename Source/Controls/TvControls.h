#pragma once

// The TV app's player controls over the film (Glassier's TvPlayerControls): the pointer and the keys to the film, the buttons' press springs,
// the fades.
#include "Controls/ChaptersPopover.h"
#include "Controls/Ramp.h"
#include "Controls/Style.h"

#include <Glassier/Components/GlassInteraction.h>
#include <Glassier/Components/SliderKnobMotion.h>
#include <Glassier/Components/TvPlayerControls.h>
#include <Glassier/Material/GlowTreeLayers.h>
#include <Glassier/Runtime/Spring.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Lumen {

class TvControls final : public Style {
public:
    TvControls(std::shared_ptr<Media> media, std::shared_ptr<Menus> menus, std::filesystem::path assets);

    bool Update(const Stage& stage, std::vector<Glassier::Render::Layer*>& order, std::string* error) override;
    void Release() override;
    void Pointer(Glassier::Runtime::PointerPhase phase, Glassier::Point at) override;
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase, Glassier::Runtime::KeyModifiers modifiers) override;
    bool Moving() const override;
    bool Shown() const override { return visibility_.Shown(); }
    std::optional<double> Wake() const override;
    std::optional<Pointed> OnTimeline() const override;
    // What the TV app keeps free under the subtitles (verticalLegibleContentInsets), more while the controls show.
    double CardInset() const override { return 128.0; }
    double CaptionInset() const override { return visibility_.Shown() ? 66.0 : 30.0; }
    void Hold() override;
    // The timeline held as a scrub holds it (a check).
    void HoldScrub();
    ChaptersPopover& Chapters() { return chapters_; }

private:
    // The first five in the order of the model's `itemFill`. More is the compact size's Speed. Upper is the volume's platter: the pointer over
    // the upper HUD's controls holds them all up.
    enum Control { FullScreenItem, AudioItem, SpeedItem, ChaptersItem, SubtitlesItem, SkipBack, Play, SkipForward, Timeline, Volume, Mute, Upper };
    static constexpr int kItems = 5;
    // How far a transport button's glass is pressed, on its spring: the release bounces.
    struct Button {
        Glassier::Runtime::Spring scale{{Glassier::Components::TvPressDuration, 1.0}, 0.0};
        void Depress(bool down);
    };

    void Told(int id, Glassier::Runtime::PointerPhase phase, Glassier::Point at, bool inside) override;
    void Press(Glassier::Point at);
    void Drag(Glassier::Point at);
    void End(bool act);
    void OpenItem(Control item, bool pressed);
    void OpenChapters();
    // Ten seconds back or on, within the film.
    void Skip(double direction);
    void Place();
    // What the pointer, a press and an open menu make of the items and of the controls' staying up.
    void Follow(double now);
    Glassier::Rect ItemFrame(const Glassier::Rect& item) const { return Glassier::Components::TvItemHoverFrame(item, layout_.auxiliary.height); }
    Glassier::Components::TvControlsModel Model(double now) const;

    ChaptersPopover chapters_;
    Glassier::Components::TvControlsLayout layout_;
    Glassier::Components::TvControlsVisibility visibility_;
    std::optional<Control> press_;
    std::optional<Control> open_;   // the item whose menu is open
    Ramp shown_{0.0, Glassier::Components::TvControlsFadeDuration, Glassier::Components::EaseInEaseOutPoints};
    Ramp scrubbing_{0.0, Glassier::Components::TvScrubFadeDuration, Glassier::Components::EaseInEaseOutPoints};
    std::vector<Ramp> fills_{static_cast<std::size_t>(kItems), Ramp{0.0, Glassier::Components::TvItemFillDuration, Glassier::Components::EaseInEaseOutPoints}};
    Button buttons_[3];
    // The interactive glasses, in the order of the model's `flex`.
    std::array<Glassier::Rect, 5> Glasses() const { return {layout_.skipBack, layout_.play, layout_.skipForward, layout_.displayMode, layout_.auxiliary}; }
    Glassier::Components::GlassInteraction glass_[5];
    std::vector<std::unique_ptr<Glassier::Material::Glow::GlowTreeLayers>> glows_;
    std::unique_ptr<Glassier::Components::ControlLayers> symbols_;
    // The sliders' knobs, the timeline's then the volume's: glass and grown while held, on their own motion.
    Glassier::Components::SliderKnobMotion knobs_[2];
    Glassier::Components::SliderKnobPose poses_[2];
    std::optional<double> last_;   // the last frame's time
    int chaptersWait_ = 40;        // frames before the popover a check asked for: what is behind it is read as it opens
};

} // namespace Lumen

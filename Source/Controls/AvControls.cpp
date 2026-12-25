#include "Controls/AvControls.h"

#include "Captions.h"

#include <Glassier/Components/GlassFlex.h>

#include <algorithm>
#include <cstdio>
#include <utility>

namespace Lumen {

using namespace Glassier;
namespace C = Glassier::Components;
using Runtime::PointerPhase;

bool AvControls::Update(const Stage& stage, std::vector<Render::Layer*>& order, std::string* error) {
    if (!Prepare(stage.renderer, error)) return false;
    if (!symbols_ && !(symbols_ = MakeLayers(stage.renderer, error))) return false;
    const double now = stage.now;
    if (panel_ && layout_.barShown) {
        if (*panel_ == Panel::Speeds) OpenMenu(Speed, false);
        if (*panel_ == Panel::Subtitles && layout_.subtitles.width > 0.0) OpenMenu(Subtitles, false);
        panel_.reset();
    }
    // The controls stay while their menu is open.
    if (menus_->Open()) visibility_.PointerMoved(now);
    visibility_.Advance(now);
    shown_.To(visibility_.Shown() ? 1.0 : 0.0, now);
    // The transport buttons' flex and glow run on, each over its glass at rest.
    const std::array<Rect, 3> circles = Circles();
    for (std::size_t i = 0; i < circles.size(); ++i) {
        std::optional<C::GlassFlexSettings> settings;
        if (circles[i].width > 0.0) settings = C::GlassFlexSettingsOf(C::GlassFlexVariant::Automatic, {circles[i].width, circles[i].height});
        glass_[i].Step(settings, circles[i], {0.0, 0.0}, now);
    }
    const C::PlayerControlsScene scene = C::MakePlayerControls(Model(now), stage.body, stage.scale, measure_.get());
    layout_ = scene.layout;
    Place();
    DrawGlasses(stage, scene);
    symbols_->Update(stage.renderer.Layers(), scene.symbols, {}, stage.body, stage.scale);
    order.push_back(&layers_->Root());
    while (glows_.size() < scene.glows.size()) glows_.push_back(std::make_unique<Material::Glow::GlowTreeLayers>());
    for (std::size_t i = 0; i < scene.glows.size(); ++i) {
        glows_[i]->Update(scene.glows[i].values, true, scene.glows[i].frame, scene.glows[i].cornerRadius, stage.scale);
        order.push_back(&glows_[i]->Root());
    }
    order.push_back(&symbols_->Root());
    return true;
}

void AvControls::DrawGlasses(const Stage& stage, const C::PlayerControlsScene& scene) {
    if (!adaptive_) {
        layers_->Update(stage.renderer.Layers(), scene.parts, scene.glasses, stage.body, stage.scale);
        return;
    }
    std::vector<C::ControlGlass> glasses = scene.glasses;
    for (C::ControlGlass& glass : glasses)
        if (glass.shape.configuration.Variant == Material::Recipe::GlassVariant::Regular) glass.shape.configuration.Options |= Material::Recipe::GlassOptionAdaptive;
    layers_->SetTime(stage.now);
    layers_->Update(stage.renderer.Layers(), scene.parts, glasses, stage.body, stage.scale);
    seen_.resize(std::max(seen_.size(), glasses.size()), -1.0f);
    for (std::size_t i = 0; i < glasses.size(); ++i)
        if (const std::optional<float> luminance = layers_->AdaptedLuminance(i); luminance && seen_[i] != *luminance) {
            seen_[i] = *luminance;
            std::fprintf(stderr, "Lumen: glass %zu luminance %.5f, %s\n", i, *luminance, layers_->Adapted(i) == Appearance::Dark ? "dark" : "light");
        }
}

void AvControls::Release() {
    if (symbols_) symbols_->Release();
    glows_.clear(), symbols_.reset();
    Style::Release();
}

void AvControls::Hold() {
    Style::Hold();
    visibility_.SetPointerOverControls(true);
}

// Where the controls are for the pointer; none while they are hidden.
void AvControls::Place() {
    if (visibility_.Shown()) {
        if (layout_.displayModeShown) targets_.Add(FullScreenButton, layout_.displayMode);
        if (layout_.volumeShown) {
            targets_.Add(Glass, layout_.volume);
            targets_.Add(Volume, layout_.volumeSlider), targets_.Add(Volume, layout_.volumeKnob);
            targets_.Add(Mute, layout_.volumeButton);
        }
        targets_.Add(SkipBack, layout_.skipBack, true), targets_.Add(SkipForward, layout_.skipForward, true), targets_.Add(Play, layout_.play, true);
        if (layout_.barShown) {
            targets_.Add(Glass, layout_.bar);
            targets_.Add(Speed, layout_.speed), targets_.Add(Subtitles, layout_.subtitles);
            targets_.Add(Scrubber, layout_.scrubber), targets_.Add(Scrubber, layout_.knob);
        }
    }
    targets_.Commit();
    visibility_.SetPointerOverControls(held_ || targets_.Hovered());
}

void AvControls::Pointer(PointerPhase phase, Point at) {
    if (phase == PointerPhase::Leave || phase == PointerPhase::Cancel) visibility_.PointerExited();
    else visibility_.PointerMoved(Now());
    targets_.Pointer(phase, at);
    visibility_.SetPointerOverControls(held_ || targets_.Hovered());
    // The glasses' flex: a press goes to the one it lands on, everything else to the three.
    const std::array<Rect, 3> circles = Circles();
    for (int i = 0; i < 3; ++i)
        if (circles[static_cast<std::size_t>(i)].width > 0.0 && (phase != PointerPhase::Down || press_ == static_cast<Control>(i)))
            glass_[i].Pointer(phase, at, circles[static_cast<std::size_t>(i)]);
    // The menu that opened takes the rest of the press.
    if (phase == PointerPhase::Down && menus_->Open()) targets_.Pointer(PointerPhase::Cancel, at);
}

void AvControls::Told(int id, PointerPhase phase, Point at, bool inside) {
    if (phase == PointerPhase::Down) press_ = static_cast<Control>(id), Press(at);
    else if (press_ && phase == PointerPhase::Drag) Drag(at);
    else if (press_ && (phase == PointerPhase::Up || phase == PointerPhase::Cancel)) End(phase == PointerPhase::Up && inside);
}

void AvControls::Press(Point at) {
    const double now = Now();
    const Control control = *press_;
    // A knob is held where it was caught; elsewhere on its bar it comes to the pointer by its middle.
    const auto caught = [&](const Rect& knob) {
        const bool on = at.x >= knob.x && at.x < knob.x + knob.width && at.y >= knob.y && at.y < knob.y + knob.height;
        grab_ = on ? at.x - knob.x : knob.width * 0.5;
        return on;
    };
    if (control == Scrubber) {
        const bool on = caught(layout_.knob);
        resume_ = !media_->Paused();
        media_->SetPaused(true);   // the film waits while the scrubber is held
        scrub_ = Played();
        if (!on) Drag(at);
        visibility_.SetScrubbing(true);
        transport_.To(0.0, now);
    } else if (control == Volume) {
        media_->SetMuted(false);   // dragging the slider unmutes
        if (!caught(layout_.volumeKnob)) Drag(at);
    } else if (control == Speed || control == Subtitles) {
        press_.reset();
        OpenMenu(control, true);
    } else if (control < kButtons) {
        pressed_[control].To(1.0, now);
    }
}

void AvControls::Drag(Point at) {
    if (*press_ == Scrubber) {
        scrub_ = C::PlayerScrubberValue(layout_.scrubber, at.x, grab_);
        media_->Seek(*scrub_ * media_->Duration());
    } else if (*press_ == Volume) {
        media_->SetVolume(C::PlayerVolumeValue(layout_.volumeSlider, at.x, grab_));
    }
}

void AvControls::End(bool act) {
    const double now = Now();
    const Control control = *std::exchange(press_, std::nullopt);
    // A held button stays pressed until the release, wherever the pointer goes.
    if (control < kButtons) pressed_[control].To(0.0, now);
    if (control == Scrubber) {
        media_->SetPaused(!resume_);
        scrub_.reset();
        visibility_.SetScrubbing(false);
        transport_.To(1.0, now);
    }
    if (!act) return;
    if (control == Mute) media_->SetMuted(!media_->Muted());
    if (control == FullScreenButton && host_ != nullptr) host_->ToggleFullScreen();
    if (control == Play) media_->SetPaused(!media_->Paused());
    if (control == SkipBack) media_->Seek(media_->Position() - C::PlayerSkipSeconds);
    if (control == SkipForward) media_->Seek(media_->Position() + C::PlayerSkipSeconds);
}

void AvControls::OpenMenu(Control button, bool pressed) {
    C::MenuRequest request = button == Speed
                                 ? C::PlayerSpeedMenu(media_->Rate(), layout_.speed, [media = media_](double rate) { media->SetRate(rate); })
                                 : C::PlayerSubtitlesMenu(SubtitleChoicesOf(*media_), layout_.subtitles, [media = media_](std::optional<std::size_t> track) { media->SetSubtitles(track); });
    request.pressed = pressed;
    if (pressed) {
        pressed_[button].To(1.0, Now());
        request.closed = [this, button] {
            pressed_[button].To(0.0, Now());
            if (host_ != nullptr) host_->RequestFrame();
        };
    }
    menus_->Ask(std::move(request));
}

bool AvControls::Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    using Runtime::Key;
    const bool down = phase == Runtime::KeyPhase::Down;
    const bool optionAlone = modifiers.option && !modifiers.shift && !modifiers.control;
    switch (key) {
    case Key::Space:
        if (down) media_->SetPaused(!media_->Paused());
        return true;
    case Key::Home:
        if (down) media_->Seek(0.0);
        return true;
    case Key::End:
        if (down) media_->Seek(media_->Duration());
        return true;
    case Key::Up:
    case Key::Down:
        // The volume by a sixteenth, unmuting.
        if (down && !modifiers.option && !modifiers.control) {
            media_->SetMuted(false);
            media_->SetVolume(media_->Volume() + (key == Key::Up ? 1.0 : -1.0) * C::PlayerVolumeStep);
        }
        return true;
    case Key::Left:
    case Key::Right:
        // Option alone: the film's start or end. The frame's step and the scan are not written.
        if (down && optionAlone) media_->Seek(key == Key::Left ? 0.0 : media_->Duration());
        return true;
    default:
        return false;
    }
}

bool AvControls::Moving() const {
    const double now = Now();
    return shown_.Moving(now) || (shown_.Value(now) > 0.5) != visibility_.Shown() || transport_.Moving(now) || panel_ || std::ranges::any_of(glass_, [](const auto& glass) { return glass.NeedsFrame(); }) ||
           std::ranges::any_of(pressed_, [now](const Ramp& ramp) { return ramp.Moving(now); });
}

std::optional<double> AvControls::Wake() const {
    if (const std::optional<double> deadline = visibility_.Deadline()) return std::max(*deadline - Now(), 0.0);
    return std::nullopt;
}

C::PlayerControlsModel AvControls::Model(double now) const {
    C::PlayerControlsModel model;
    model.playing = press_ == Scrubber ? resume_ : !media_->Paused();
    model.seekable = media_->Duration() > 0.0;
    model.value = scrub_ ? *scrub_ : Played();
    model.length = media_->Duration();
    model.opacity = shown_.Value(now);
    model.transport = transport_.Value(now);
    for (int i = 0; i < 3; ++i) model.flex[i] = glass_[i].Flex(), model.glow[i] = glass_[i].Glow();
    for (std::size_t i = 0; i < pressed_.size(); ++i) model.pressed[i] = pressed_[i].Value(now);
    model.fullScreen = FullScreen();
    model.top = Top();
    model.fullScreenButton = true;   // showsFullScreenToggleButton, which a program sets: this one does
    model.sound = media_->HasSound();
    model.subtitles = !media_->SubtitleTracks().empty();
    model.volume = media_->Volume(), model.muted = media_->Muted();
    return model;
}

} // namespace Lumen

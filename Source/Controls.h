#pragma once

// The player's controls: Glassier's player controls (Components/PlayerControls.h) over the film, moved by the pointer and the keys.

#include "Captions.h"
#include "Media/Media.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassFlex.h>
#include <Glassier/Components/GlassInteraction.h>
#include <Glassier/Material/Glow/GlowTreeLayers.h>
#include <Glassier/Components/MenuOverlay.h>
#include <Glassier/Platform/MenuHost.h>
#include <Glassier/Components/PlayerControls.h>
#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/Platform/WindowHost.h>
#include <Glassier/Platform/WindowRenderer.h>
#include <Glassier/Runtime/Input.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>
#include <string>

namespace Lumen {

class Controls {
public:
    Controls(std::shared_ptr<Media> media, std::filesystem::path assets) : media_(std::move(media)), assets_(std::move(assets)) {}

    // The controls' layers for a body, as they are now, bottom first: the controls, then the speed menu over them. Empty and *error on
    // a failure.
    std::span<Glassier::Render::Layer* const> Update(Glassier::Platform::WindowRenderer& renderer, Glassier::Size body, double scale,
                                                     Glassier::Appearance appearance, std::string* error) {
        using namespace Glassier;
        if (!layers_) {
            layers_ = std::make_unique<Components::ControlLayers>();
            if (!layers_->SetFonts(renderer.Context(), Asset::SystemFont(assets_), assets_, error)) return {};
            symbols_ = std::make_unique<Components::ControlLayers>();
            if (!symbols_->SetFonts(renderer.Context(), Asset::SystemFont(assets_), assets_, error)) return {};
            measure_ = Components::MakeSystemLabelMeasure(Asset::SystemFont(assets_), error, assets_);
            if (!measure_) return {};
            menus_ = std::make_unique<Components::MenuOverlay>();
            if (!menus_->Prepare(renderer.Context(), Asset::SystemFont(assets_), assets_, error)) return {};
        }
        appearance_ = appearance;
        const double now = Now();
        if (speeds_ && layout_.barShown) {
            asked_ = Components::PlayerSpeedMenu(media_->Rate(), layout_.speed, [media = media_](double rate) { media->SetRate(rate); });
            asked_->pressed = false, speeds_ = false;
        }
        if (subtitles_ && layout_.subtitles.width > 0.0) asked_ = SubtitlesMenu(), asked_->pressed = false, subtitles_ = false;
        if (asked_ && popupFlags_) Popup();
        if (asked_) {
            menus_->Show(std::move(*asked_), *measure_, {0.0, 0.0, body.width, body.height}, appearance, scale, now);
            asked_.reset();
        }
        menus_->Step(now);
        // The controls stay while their menu is open.
        if (MenuOpen()) visibility_.PointerMoved(now);
        visibility_.Advance(now);
        Follow(now);
        body_ = body;
        // The transport buttons' flex and glow run on, each over its glass at rest.
        const Rect circles[3] = {layout_.skipBack, layout_.play, layout_.skipForward};
        for (int i = 0; i < 3; ++i) {
            std::optional<Components::GlassFlexSettings> settings;
            if (circles[i].width > 0.0) settings = Components::GlassFlexSettingsOf(Components::GlassFlexVariant::Automatic, {circles[i].width, circles[i].height});
            glass_[i].Step(settings, circles[i], {0.0, 0.0}, now);
        }
        const Components::PlayerControlsScene scene = Components::MakePlayerControls(Model(now), body, scale, measure_.get());
        layout_ = scene.layout;
        if (adaptive_) {
            // Lumen's own: AVKit turns the adaptation of its glasses off; with --adaptive the regular ones follow the film behind them.
            std::vector<Components::ControlGlass> glasses = scene.glasses;
            for (Components::ControlGlass& glass : glasses)
                if (glass.shape.configuration.Variant == Material::Recipe::GlassVariant::Regular)
                    glass.shape.configuration.Options |= Material::Recipe::GlassOptionAdaptive;
            layers_->SetTime(now);
            layers_->Update(renderer.Layers(), scene.parts, glasses, body, scale);
            for (std::size_t i = 0; i < glasses.size(); ++i) {
                const std::optional<float> luminance = layers_->AdaptedLuminance(i);
                if (luminance && (i >= seen_.size() || seen_[i] != *luminance)) {
                    seen_.resize(std::max(seen_.size(), i + 1), -1.0f), seen_[i] = *luminance;
                    std::fprintf(stderr, "Lumen: glass %zu luminance %.5f, %s\n", i, *luminance,
                                 layers_->Adapted(i) == Appearance::Dark ? "dark" : "light");
                }
            }
        } else
        layers_->Update(renderer.Layers(), scene.parts, scene.glasses, body, scale);
        symbols_->Update(renderer.Layers(), scene.symbols, {}, body, scale);
        menus_->Update(renderer.Layers(), body, scale);
        order_ = {&layers_->Root()};
        while (glows_.size() < scene.glows.size()) glows_.push_back(std::make_unique<Material::Glow::GlowTreeLayers>());
        for (std::size_t i = 0; i < scene.glows.size(); ++i) {
            glows_[i]->Update(scene.glows[i].values, true, scene.glows[i].frame, scene.glows[i].cornerRadius, scale);
            order_.push_back(&glows_[i]->Root());
        }
        order_.push_back(&symbols_->Root());
        order_.push_back(&menus_->Root());
        return order_;
    }
    void Release() {
        if (menus_) menus_->Release();
        if (popups_) popups_->Release();
        popups_.reset();
        if (symbols_) symbols_->Release();
        glows_.clear();
        menus_.reset(), layers_.reset(), symbols_.reset(), measure_.reset();
    }
    // The window's host, for the full screen button; null as it goes.
    void SetAdaptive(bool adaptive) { adaptive_ = adaptive; }
    void SetHost(Glassier::Platform::WindowHost* host) { host_ = host; }
    // The safe area's top: the title bar's height in a window, none in full screen.
    void SetTitleBar(double height) { titleBar_ = height; }
    // The controls held shown, for a check with no pointer.
    void Hold() { visibility_.SetPointerOverControls(true), held_ = true; }
    // The speed menu opened as its button would, for a check with no pointer.
    void AskSpeeds() { speeds_ = true; }
    void AskSubtitles() { subtitles_ = true; }
    // What the controls take of the window's bottom while they show, for the subtitles to stand over: AVKit leaves this to its client
    // (legibleContentInsets). The bar and its margin on both sides, Lumen's choice.
    double CaptionInset() const {
        return visibility_.Shown() && layout_.barShown ? Glassier::Components::PlayerControlsBarHeight + 2.0 * Glassier::Components::PlayerControlsMargin : 0.0;
    }
    // A menu asked by a flag opens in its own windows too, for a check.
    void PopupFlags() { popupFlags_ = true; }
    // A menu of the window's own (the context menu), shown over the controls.
    void Ask(Glassier::Components::MenuRequest request) {
        const bool pressed = request.pressed;
        asked_ = std::move(request);
        if (pressed) Popup();
    }

    // True when a frame is wanted.
    bool Pointer(const Glassier::Platform::PointerEvent& event) {
        const bool taken = Handle(event);
        Popup();   // a menu asked by the pointer opens in its own windows
        return taken;
    }

private:
    bool Handle(const Glassier::Platform::PointerEvent& event) {
        using Type = Glassier::Platform::PointerEvent::Type;
        const double now = Now();
        const Glassier::Point at = event.position;
        const Glassier::Runtime::PointerPhase phase = phases_.Of(event);
        // An open menu takes every event.
        if (menus_ && menus_->Open()) {
            menus_->OnPointer(phase, at, now);
            return true;
        }
        // The glasses' flex: a press goes to the one it lands on, everything else to the three.
        {
            const Glassier::Rect circles[3] = {layout_.skipBack, layout_.play, layout_.skipForward};
            for (int i = 0; i < 3; ++i)
                if (circles[i].width > 0.0 && (phase != Glassier::Runtime::PointerPhase::Down || (visibility_.Shown() && InCircle(circles[i], at))))
                    glass_[i].Pointer(phase, at, circles[i]);
        }
        if (event.type == Type::Leave || event.type == Type::Cancel) {
            if (event.type == Type::Cancel) EndPress(at, false);
            visibility_.PointerExited();
            visibility_.SetPointerOverControls(held_);
            return true;
        }
        const bool was = visibility_.Shown();
        visibility_.PointerMoved(now);
        visibility_.SetPointerOverControls(held_ || Over(at));
        if (event.type == Type::Down && event.button == 0 && was) {
            if (layout_.barShown && (In(layout_.knob, at) || In(layout_.scrubber, at))) {
                // On the knob it is held where it was caught; elsewhere on the bar it comes to the pointer by its middle.
                const bool caught = In(layout_.knob, at);
                press_ = Press::Knob, grab_ = caught ? at.x - layout_.knob.x : layout_.knob.width * 0.5;
                resume_ = !media_->Paused();
                media_->SetPaused(true);   // the film waits while the scrubber is held
                scrub_ = caught ? Value() : Glassier::Components::PlayerScrubberValue(layout_.scrubber, at.x, grab_);
                if (!caught) media_->Seek(*scrub_ * media_->Duration());
                visibility_.SetScrubbing(true);
                fadeFrom_ = Transport(now), fadeTo_ = 0.0, fadeAt_ = now;
            } else if (layout_.volumeShown && (In(layout_.volumeKnob, at) || In(layout_.volumeSlider, at))) {
                // The slider: dragging it unmutes.
                const bool caught = In(layout_.volumeKnob, at);
                press_ = Press::Volume, grab_ = caught ? at.x - layout_.volumeKnob.x : layout_.volumeKnob.width * 0.5;
                media_->SetMuted(false);
                if (!caught) media_->SetVolume(Glassier::Components::PlayerVolumeValue(layout_.volumeSlider, at.x, grab_));
            } else if (layout_.volumeShown && In(layout_.volumeButton, at)) {
                press_ = Press::Mute, Depress(press_, true, now);
            } else if (layout_.displayModeShown && In(layout_.displayMode, at)) {
                press_ = Press::FullScreen, Depress(press_, true, now);
            } else if (layout_.barShown && layout_.subtitles.width > 0.0 && In(layout_.subtitles, at)) {
                asked_ = SubtitlesMenu();
                HoldMenu(Press::Subtitles, now);
            } else if (layout_.barShown && In(layout_.speed, at)) {
                // The speed button opens its menu at the press; the release may choose in it.
                asked_ = Glassier::Components::PlayerSpeedMenu(media_->Rate(), layout_.speed, [media = media_](double rate) { media->SetRate(rate); });
                HoldMenu(Press::Speed, now);
            } else if (InCircle(layout_.play, at)) {
                press_ = Press::Play, Depress(press_, true, now);
            } else if (layout_.transport.skips && InCircle(layout_.skipBack, at)) {
                press_ = Press::Back, Depress(press_, true, now);
            } else if (layout_.transport.skips && InCircle(layout_.skipForward, at)) {
                press_ = Press::Forward, Depress(press_, true, now);
            }
        } else if (event.type == Type::Move && press_ == Press::Knob) {
            scrub_ = Glassier::Components::PlayerScrubberValue(layout_.scrubber, at.x, grab_);
            media_->Seek(*scrub_ * media_->Duration());
        } else if (event.type == Type::Move && press_ == Press::Volume) {
            media_->SetVolume(Glassier::Components::PlayerVolumeValue(layout_.volumeSlider, at.x, grab_));
        } else if (event.type == Type::Up && event.button == 0) {
            EndPress(at, true);
        }
        return true;
    }

    // True when the key was taken.
public:
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase, Glassier::Runtime::KeyModifiers modifiers) {
        using Glassier::Runtime::Key;
        if (menus_ && menus_->Open()) {
            menus_->OnKey(key, phase, Now());
            return true;
        }
        const bool down = phase == Glassier::Runtime::KeyPhase::Down;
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
                media_->SetVolume(media_->Volume() + (key == Key::Up ? 1.0 : -1.0) * Glassier::Components::PlayerVolumeStep);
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

    // Whether the controls still move, and when they next change without an event.
    bool Moving() const {
        const double now = Now();
        return now - fadeAt_ < Glassier::Components::PlayerScrubFadeDuration || now - shownAt_ < Glassier::Components::PlayerControlsFadeDuration ||
               shown_ != visibility_.Shown() || asked_.has_value() || (menus_ && menus_->NeedsFrame()) || glass_[0].NeedsFrame() || glass_[1].NeedsFrame() ||
               glass_[2].NeedsFrame() || Depressing(now);
    }
    std::optional<double> Wake() const {
        if (const std::optional<double> deadline = visibility_.Deadline()) return std::max(*deadline - Now(), 0.0);
        return std::nullopt;
    }

private:
    enum class Press { None, Play, Back, Forward, Knob, Volume, Mute, FullScreen, Speed, Subtitles };

    Glassier::Components::MenuRequest SubtitlesMenu() const {
        return Glassier::Components::PlayerSubtitlesMenu(SubtitleChoicesOf(*media_), layout_.subtitles, [media = media_](std::optional<std::size_t> track) { media->SetSubtitles(track); });
    }
    // A button's press lasts as long as the menu it asked for.
    void HoldMenu(Press press, double now) {
        Depress(press, true, now);
        asked_->closed = [this, press] {
            Depress(press, false, Now());
            if (host_ != nullptr) host_->RequestFrame();
        };
    }

    static double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    static bool In(const Glassier::Rect& r, Glassier::Point p) { return p.x >= r.x && p.x < r.x + r.width && p.y >= r.y && p.y < r.y + r.height; }
    static bool InCircle(const Glassier::Rect& r, Glassier::Point p) {
        const double dx = p.x - (r.x + r.width * 0.5), dy = p.y - (r.y + r.height * 0.5);
        return r.width > 0.0 && dx * dx + dy * dy <= r.width * r.width * 0.25;
    }
    bool Over(Glassier::Point p) const {
        return (layout_.barShown && In(layout_.bar, p)) || (layout_.volumeShown && In(layout_.volume, p)) || (layout_.displayModeShown && In(layout_.displayMode, p)) || InCircle(layout_.play, p) || InCircle(layout_.skipBack, p) || InCircle(layout_.skipForward, p);
    }
    double Value() const {
        const double duration = media_->Duration();
        return duration > 0.0 ? std::clamp(media_->Position() / duration, 0.0, 1.0) : 0.0;
    }
    double Transport(double now) const {
        const double t = Glassier::Components::TimingFunctionAt(Glassier::Components::EaseInEaseOutPoints, now - fadeAt_, Glassier::Components::PlayerScrubFadeDuration);
        return fadeFrom_ + (fadeTo_ - fadeFrom_) * std::clamp(t, 0.0, 1.0);
    }
    // The whole's fade starts when the visibility changes, from where the last one had come.
    void Follow(double now) {
        if (shown_ == visibility_.Shown()) return;
        opacityFrom_ = Opacity(now);
        shown_ = visibility_.Shown(), shownAt_ = now;
    }
    double Opacity(double now) const {
        const double t = std::clamp((now - shownAt_) / Glassier::Components::PlayerControlsFadeDuration, 0.0, 1.0);
        return opacityFrom_ + ((shown_ ? 1.0 : 0.0) - opacityFrom_) * t;
    }
    Glassier::Components::PlayerControlsModel Model(double now) const {
        Glassier::Components::PlayerControlsModel model;
        model.playing = press_ == Press::Knob ? resume_ : !media_->Paused();
        model.seekable = media_->Duration() > 0.0;
        model.value = scrub_ ? *scrub_ : Value();
        model.length = media_->Duration();
        model.opacity = Opacity(now);
        model.transport = Transport(now);
        for (int i = 0; i < 3; ++i) model.flex[i] = glass_[i].Flex(), model.glow[i] = glass_[i].Glow();
        for (int i = 0; i < 7; ++i) model.pressed[i] = Pressed(i, now);
        model.fullScreen = host_ != nullptr && host_->IsFullScreen();
        model.top = model.fullScreen ? 0.0 : titleBar_;
        model.fullScreenButton = true;   // showsFullScreenToggleButton, which a program sets: this one does
        model.sound = media_->HasSound();
        model.subtitles = !media_->SubtitleTracks().empty();
        model.volume = media_->Volume(), model.muted = media_->Muted();
        return model;
    }
    // The pressed look's buttons, in the model's order; -1 for another press. A held button stays pressed until the release, wherever
    // the pointer goes.
    static int ButtonOf(Press press) {
        switch (press) {
        case Press::Back: return 0;
        case Press::Play: return 1;
        case Press::Forward: return 2;
        case Press::FullScreen: return 3;
        case Press::Mute: return 4;
        case Press::Speed: return 5;
        case Press::Subtitles: return 6;
        default: return -1;
        }
    }
    void Depress(Press press, bool down, double now) {
        const int i = ButtonOf(press);
        if (i < 0 || depress_[i].to == (down ? 1.0 : 0.0)) return;
        depress_[i] = {Pressed(i, now), down ? 1.0 : 0.0, now};
    }
    double Pressed(int i, double now) const {
        const double t = Glassier::Components::TimingFunctionAt(Glassier::Components::EaseOutPoints, now - depress_[i].at, Glassier::Components::PlayerPressDuration);
        return depress_[i].from + (depress_[i].to - depress_[i].from) * std::clamp(t, 0.0, 1.0);
    }
    bool Depressing(double now) const {
        for (const Depression& d : depress_)
            if (now - d.at < Glassier::Components::PlayerPressDuration) return true;
        return false;
    }
    void EndPress(Glassier::Point at, bool act) {
        Depress(press_, false, Now());
        const Press press = std::exchange(press_, Press::None);
        if (press == Press::Knob) {
            media_->SetPaused(!resume_);
            scrub_.reset();
            visibility_.SetScrubbing(false);
            const double now = Now();
            fadeFrom_ = Transport(now), fadeTo_ = 1.0, fadeAt_ = now;
        } else if (act && press == Press::Mute && In(layout_.volumeButton, at)) {
            media_->SetMuted(!media_->Muted());
        } else if (act && press == Press::FullScreen && In(layout_.displayMode, at)) {
            if (host_ != nullptr) host_->ToggleFullScreen();
        } else if (act && press == Press::Play && InCircle(layout_.play, at)) {
            media_->SetPaused(!media_->Paused());
        } else if (act && press == Press::Back && InCircle(layout_.skipBack, at)) {
            media_->Seek(media_->Position() - Glassier::Components::PlayerSkipSeconds);
        } else if (act && press == Press::Forward && InCircle(layout_.skipForward, at)) {
            media_->Seek(media_->Position() + Glassier::Components::PlayerSkipSeconds);
        }
    }

    // A menu in windows of its own over this one (Glassier's MenuHost), so it may leave the window; the film behind it is as it was
    // when the menu came.
    void Popup() {
        if (!asked_ || host_ == nullptr || !measure_) return;
        if (!popups_) popups_ = std::make_unique<Glassier::Platform::MenuHost>(*host_, Glassier::Asset::SystemFont(assets_), assets_);
        std::string failure;
        popups_->Show(std::move(*asked_), *measure_, appearance_, [](const std::function<void()>& run) { run(); }, &failure);
        asked_.reset();
    }
    bool popupFlags_ = false;
    bool adaptive_ = false;
    std::vector<float> seen_;
    bool MenuOpen() const { return (menus_ && menus_->Open()) || (popups_ && popups_->Open()); }
    std::unique_ptr<Glassier::Platform::MenuHost> popups_;
    Glassier::Appearance appearance_ = Glassier::Appearance::Dark;
    std::shared_ptr<Media> media_;
    std::filesystem::path assets_;
    std::unique_ptr<Glassier::Components::ControlLayers> layers_;
    Glassier::Components::PlayerControlsVisibility visibility_;
    Glassier::Components::PlayerControlsLayout layout_;
    Glassier::Size body_;
    Press press_ = Press::None;
    double grab_ = 0.0;
    bool resume_ = false, held_ = false, speeds_ = false, subtitles_ = false;
    struct Depression {
        double from = 0.0, to = 0.0, at = -1.0;
    };
    Depression depress_[7];
    Glassier::Components::GlassInteraction glass_[3];
    std::unique_ptr<Glassier::Components::ControlLayers> symbols_;
    std::vector<std::unique_ptr<Glassier::Material::Glow::GlowTreeLayers>> glows_;
    Glassier::Platform::WindowHost* host_ = nullptr;
    double titleBar_ = 0.0;
    std::optional<double> scrub_;
    double fadeFrom_ = 1.0, fadeTo_ = 1.0, fadeAt_ = -1e9;
    std::unique_ptr<Glassier::Components::LabelMeasure> measure_;
    std::unique_ptr<Glassier::Components::MenuOverlay> menus_;
    std::optional<Glassier::Components::MenuRequest> asked_;
    Glassier::Platform::PressPhases phases_;
    std::vector<Glassier::Render::Layer*> order_;
    bool shown_ = false;
    double shownAt_ = -1e9, opacityFrom_ = 0.0;
};

} // namespace Lumen

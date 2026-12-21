#pragma once

// The TV app's player controls over the film (Glassier's TvPlayerControls): the pointer and the keys to the film, the buttons'
// press springs, the fade.

#include "Media/Media.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/Components/TvPlayerControls.h>
#include <Glassier/Platform/WindowHost.h>
#include <Glassier/Platform/WindowRenderer.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/Spring.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Lumen {

class TvControls {
public:
    TvControls(std::shared_ptr<Media> media, std::filesystem::path assets) : media_(std::move(media)), assets_(std::move(assets)) {}

    std::span<Glassier::Render::Layer* const> Update(Glassier::Platform::WindowRenderer& renderer, Glassier::Size body, double scale, Glassier::Appearance,
                                                     std::string* error) {
        using namespace Glassier;
        if (!layers_) {
            layers_ = std::make_unique<Components::ControlLayers>();
            if (!layers_->SetFonts(renderer.Context(), Asset::SystemFont(assets_), assets_, error)) return {};
            measure_ = Components::MakeSystemLabelMeasure(Asset::SystemFont(assets_), error, assets_);
            if (!measure_) return {};
        }
        const double now = Now();
        visibility_.SetPlaying(!media_->Paused(), now);
        visibility_.Advance(now);
        if (shown_ != visibility_.Shown()) opacityFrom_ = Opacity(now), shown_ = visibility_.Shown(), shownAt_ = now;
        const double step = last_ ? std::clamp(now - *last_, 0.0, 0.1) : 0.0;
        last_ = now;
        for (Button& button : buttons_) button.scale.Advance(step), button.tint.Advance(step);
        const Components::TvControlsScene scene = Components::MakeTvControls(Model(now), body, scale, measure_.get());
        layout_ = scene.layout;
        layers_->Update(renderer.Layers(), scene.parts, scene.glasses, body, scale);
        order_ = {&layers_->Root()};
        return order_;
    }
    void Release() { layers_.reset(), measure_.reset(); }
    void SetHost(Glassier::Platform::WindowHost* host) { host_ = host; }
    void SetTitleBar(double height) { titleBar_ = height; }
    void Hold() { held_ = true, visibility_.SetHeld(true, Now()); }

    bool Pointer(const Glassier::Platform::PointerEvent& event) {
        using Type = Glassier::Platform::PointerEvent::Type;
        namespace C = Glassier::Components;
        const double now = Now();
        const Glassier::Point at = event.position;
        if (event.type == Type::Leave || event.type == Type::Cancel) {
            if (event.type == Type::Cancel) EndPress(at, false);
            visibility_.PointerExited();
            return true;
        }
        const bool was = visibility_.Shown();
        visibility_.PointerMoved(at, now, !media_->Paused());
        if (event.type == Type::Down && event.button == 0 && was) {
            if (In(layout_.thumb, at) || In(layout_.bar, at)) {
                press_ = Press::Timeline, grab_ = In(layout_.thumb, at) ? at.x - layout_.thumb.x : C::TvThumbWidth * 0.5;
                visibility_.SetHeld(true, now);   // no timer while the timeline is scrubbed
                Scrub(at);
            } else if (In(layout_.volumeThumb, at) || In(layout_.volumeSlider, at)) {
                press_ = Press::Volume, grab_ = In(layout_.volumeThumb, at) ? at.x - layout_.volumeThumb.x : C::TvThumbWidth * 0.5;
                media_->SetMuted(false);
                media_->SetVolume(C::TvSliderValue(layout_.volumeSlider, at.x, grab_));
            } else if (In(layout_.volumeSymbol, at)) {
                press_ = Press::Mute;
            } else if (InCircle(layout_.displayMode, at)) {
                press_ = Press::FullScreen;
            } else if (InCircle(layout_.play, at)) {
                press_ = Press::Play, Depress(1, true);
            } else if (InCircle(layout_.skipBack, at)) {
                press_ = Press::Back, Depress(0, true);
            } else if (InCircle(layout_.skipForward, at)) {
                press_ = Press::Forward, Depress(2, true);
            }
        } else if (event.type == Type::Move && press_ == Press::Timeline) {
            Scrub(at);
        } else if (event.type == Type::Move && press_ == Press::Volume) {
            media_->SetVolume(C::TvSliderValue(layout_.volumeSlider, at.x, grab_));
        } else if (event.type == Type::Up && event.button == 0) {
            EndPress(at, true);
        }
        return true;
    }

    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase, Glassier::Runtime::KeyModifiers modifiers) {
        using Glassier::Runtime::Key;
        const bool down = phase == Glassier::Runtime::KeyPhase::Down;
        // The keys are taken with no modifier held.
        if (modifiers.option || modifiers.shift || modifiers.control) return false;
        if (key != Key::Space && key != Key::Left && key != Key::Right) return false;
        if (!down) return true;
        if (key == Key::Space) media_->SetPaused(!media_->Paused());
        else Skip(key == Key::Left ? -1.0 : 1.0);
        visibility_.Show(Now(), !media_->Paused());
        return true;
    }

    bool Moving() const {
        const double now = Now();
        if (now - shownAt_ < Glassier::Components::TvControlsFadeDuration || shown_ != visibility_.Shown()) return true;
        for (const Button& button : buttons_)
            if (!button.scale.Settled() || !button.tint.Settled()) return true;
        return false;
    }
    std::optional<double> Wake() const {
        if (const std::optional<double> deadline = visibility_.Deadline()) return std::max(*deadline - Now(), 0.0);
        return std::nullopt;
    }

private:
    enum class Press { None, Play, Back, Forward, Timeline, Volume, Mute, FullScreen };
    // A transport button's two states, each on its spring: the scale's release bounces, the tint's does not.
    struct Button {
        Glassier::Runtime::Spring scale{{Glassier::Components::TvPressDuration, 1.0}, 0.0};
        Glassier::Runtime::Spring tint{{Glassier::Components::TvPressDuration, 1.0}, 0.0};
    };

    static double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    static bool In(const Glassier::Rect& r, Glassier::Point p) { return p.x >= r.x && p.x < r.x + r.width && p.y >= r.y && p.y < r.y + r.height; }
    static bool InCircle(const Glassier::Rect& r, Glassier::Point p) {
        const double dx = p.x - (r.x + r.width * 0.5), dy = p.y - (r.y + r.height * 0.5);
        return r.width > 0.0 && dx * dx + dy * dy <= r.width * r.width * 0.25;
    }
    double Value() const {
        const double duration = media_->Duration();
        return duration > 0.0 ? std::clamp(media_->Position() / duration, 0.0, 1.0) : 0.0;
    }
    double Opacity(double now) const {
        const double t = Glassier::Components::TimingFunctionAt(Glassier::Components::EaseInEaseOutPoints, now - shownAt_, Glassier::Components::TvControlsFadeDuration);
        return opacityFrom_ + ((shown_ ? 1.0 : 0.0) - opacityFrom_) * std::clamp(t, 0.0, 1.0);
    }
    void Depress(int index, bool down) {
        namespace C = Glassier::Components;
        Button& button = buttons_[index];
        button.scale.SetParameters(down ? Glassier::Runtime::SpringParameters{C::TvPressDuration, 1.0} : Glassier::Runtime::SpringParameters{C::TvReleaseDuration, 1.0 - C::TvReleaseBounce});
        button.tint.SetParameters({down ? C::TvPressDuration : C::TvReleaseDuration, 1.0});
        button.scale.SetTarget(down ? 1.0 : 0.0), button.tint.SetTarget(down ? 1.0 : 0.0);
    }
    void Scrub(Glassier::Point at) {
        scrub_ = Glassier::Components::TvSliderValue(layout_.bar, at.x, grab_);
        media_->Seek(*scrub_ * media_->Duration());
    }
    // Ten seconds back or on, within the film.
    void Skip(double direction) { media_->Seek(std::clamp(media_->Position() + direction * Glassier::Components::TvSkipSeconds, 0.0, media_->Duration())); }
    void EndPress(Glassier::Point at, bool act) {
        const Press press = std::exchange(press_, Press::None);
        if (press == Press::Play) Depress(1, false);
        if (press == Press::Back) Depress(0, false);
        if (press == Press::Forward) Depress(2, false);
        if (press == Press::Timeline) {
            scrub_.reset();
            visibility_.SetHeld(held_, Now());
        } else if (!act) {
            return;
        } else if (press == Press::Play && InCircle(layout_.play, at)) {
            media_->SetPaused(!media_->Paused());
        } else if (press == Press::Back && InCircle(layout_.skipBack, at)) {
            Skip(-1.0);
        } else if (press == Press::Forward && InCircle(layout_.skipForward, at)) {
            Skip(1.0);
        } else if (press == Press::Mute && In(layout_.volumeSymbol, at)) {
            media_->SetMuted(!media_->Muted());
        } else if (press == Press::FullScreen && InCircle(layout_.displayMode, at)) {
            if (host_ != nullptr) host_->ToggleFullScreen();
        }
    }
    Glassier::Components::TvControlsModel Model(double now) const {
        Glassier::Components::TvControlsModel model;
        model.playing = !media_->Paused();
        model.value = scrub_ ? *scrub_ : Value();
        model.length = media_->Duration();
        model.opacity = Opacity(now);
        model.fullScreen = host_ != nullptr && host_->IsFullScreen();
        model.top = model.fullScreen ? 0.0 : titleBar_;
        model.sound = media_->HasSound();
        model.volume = media_->Volume(), model.muted = media_->Muted();
        for (int i = 0; i < 3; ++i) model.pressedScale[i] = buttons_[i].scale.Value(), model.pressedTint[i] = std::clamp(buttons_[i].tint.Value(), 0.0, 1.0);
        return model;
    }

    std::shared_ptr<Media> media_;
    std::filesystem::path assets_;
    std::unique_ptr<Glassier::Components::ControlLayers> layers_;
    std::unique_ptr<Glassier::Components::LabelMeasure> measure_;
    std::vector<Glassier::Render::Layer*> order_;
    Glassier::Components::TvControlsLayout layout_;
    Glassier::Components::TvControlsVisibility visibility_;
    Button buttons_[3];
    Press press_ = Press::None;
    double grab_ = 0.0;
    std::optional<double> scrub_;
    std::optional<double> last_;
    bool shown_ = false, held_ = false;
    double shownAt_ = -1.0, opacityFrom_ = 0.0;
    Glassier::Platform::WindowHost* host_ = nullptr;
    double titleBar_ = 0.0;
};

} // namespace Lumen

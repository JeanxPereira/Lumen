#include "Controls/TvControls.h"

#include "Captions.h"

#include <Glassier/Components/GlassFlex.h>

#include <algorithm>
#include <utility>

namespace Lumen {

using namespace Glassier;
namespace C = Glassier::Components;
using Runtime::PointerPhase;

TvControls::TvControls(std::shared_ptr<Media> media, std::shared_ptr<Menus> menus, std::filesystem::path assets)
    : Style(media, std::move(menus), assets), chapters_(media, assets) {}

void TvControls::Button::Depress(bool down) {
    scale.SetParameters(down ? Runtime::SpringParameters{C::TvPressDuration, 1.0} : Runtime::SpringParameters{C::TvReleaseDuration, 1.0 - C::TvReleaseBounce});
    scale.SetTarget(down ? 1.0 : 0.0);
}

bool TvControls::Update(const Stage& stage, std::vector<Render::Layer*>& order, std::string* error) {
    if (!Prepare(stage.renderer, error)) return false;
    if (!symbols_ && !(symbols_ = MakeLayers(stage.renderer, error))) return false;
    const double now = stage.now;
    chapters_.Follow();
    if (panel_ && layout_.auxiliary.width > 0.0) {
        if (*panel_ != Panel::Chapters) OpenItem(*panel_ == Panel::Tracks ? AudioItem : *panel_ == Panel::Subtitles ? SubtitlesItem : SpeedItem, false), panel_.reset();
        else if (--chaptersWait_ == 0) OpenChapters(), panel_.reset();
    }
    visibility_.SetPlaying(!media_->Paused(), now);
    Follow(now);
    visibility_.Advance(now);
    shown_.To(visibility_.Shown() ? 1.0 : 0.0, now);
    const double step = last_ ? std::clamp(now - *last_, 0.0, 0.1) : 0.0;
    last_ = now;
    for (Button& button : buttons_) button.scale.Advance(step);
    const std::array<Rect, 5> glasses = Glasses();
    for (std::size_t i = 0; i < glasses.size(); ++i) {
        std::optional<C::GlassFlexSettings> settings;
        if (glasses[i].width > 0.0) settings = C::GlassFlexSettingsOf(C::GlassFlexVariant::Automatic, {glasses[i].width, glasses[i].height});
        glass_[i].Step(settings, glasses[i], {0.0, 0.0}, now);
    }
    const Rect knobs[2] = {layout_.thumb, layout_.volumeThumb};
    const bool held[2] = {press_ == Timeline, press_ == Volume};
    for (int i = 0; i < 2; ++i) poses_[i] = knobs[i].width > 0.0 ? knobs_[i].Step(C::TvKnobInput(knobs[i], held[i]), now) : C::SliderKnobPose{};
    const C::TvControlsScene scene = C::MakeTvControls(Model(now), stage.body, stage.scale, measure_.get());
    layout_ = scene.layout;
    Place();
    layers_->Update(stage.renderer.Layers(), scene.parts, scene.glasses, stage.body, stage.scale);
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

void TvControls::Release() {
    chapters_.Release();
    if (symbols_) symbols_->Release();
    glows_.clear(), symbols_.reset();
    Style::Release();
}

void TvControls::Hold() {
    Style::Hold();
    Follow(Now());
}

void TvControls::HoldScrub() {
    press_ = Timeline, scrubbing_.Jump(1.0);
    Hold();
}

// Where the controls are for the pointer; none while they are hidden.
void TvControls::Place() {
    if (visibility_.Shown()) {
        targets_.Add(Upper, WindowButtons());
        targets_.Add(FullScreenItem, layout_.displayMode, true);
        targets_.Add(Upper, layout_.volume);
        targets_.Add(Mute, layout_.volumeSymbol);
        targets_.Add(Volume, layout_.volumeSlider), targets_.Add(Volume, layout_.volumeThumb);
        targets_.Add(SkipForward, layout_.skipForward, true), targets_.Add(SkipBack, layout_.skipBack, true), targets_.Add(Play, layout_.play, true);
        // The platter is the speed's (or More's) where no other item is.
        targets_.Add(SpeedItem, layout_.auxiliary);
        const std::pair<Control, const Rect*> items[] = {{SubtitlesItem, &layout_.subtitlesItem}, {AudioItem, &layout_.audioItem}, {ChaptersItem, &layout_.chaptersItem}};
        for (const auto& [item, frame] : items)
            if (frame->width > 0.0) targets_.Add(item, ItemFrame(*frame));
        targets_.Add(Timeline, layout_.bar), targets_.Add(Timeline, layout_.thumb);
    }
    targets_.Commit();
}

void TvControls::Follow(double now) {
    const std::optional<int> hovered = targets_.Hovered();
    const bool chapters = chapters_.Open(), menu = menus_->Open();
    if (!menu) open_.reset();
    for (int i = 0; i < kItems; ++i) {
        const bool pressed = press_ == static_cast<Control>(i) || open_ == static_cast<Control>(i) || (i == ChaptersItem && chapters);
        fills_[static_cast<std::size_t>(i)].To(pressed ? C::TvItemPressedFill : hovered == i ? C::TvItemHoverFill : 0.0, now);
    }
    const bool upper = hovered && (*hovered == FullScreenItem || *hovered == Upper || *hovered == Mute || *hovered == Volume);
    visibility_.SetHeld(held_ || upper || menu || chapters || press_ == Timeline, now);   // no timer while the timeline is scrubbed
}

void TvControls::Pointer(PointerPhase phase, Point at) {
    const double now = Now();
    if (phase == PointerPhase::Leave || phase == PointerPhase::Cancel) visibility_.PointerExited();
    else visibility_.PointerMoved(at, now, !media_->Paused());
    pointer_ = at.x;
    targets_.Pointer(phase, at);
    // The glasses' flex: a press goes to the one it lands on, everything else to them all.
    const std::array<Rect, 5> glasses = Glasses();
    for (std::size_t i = 0; i < glasses.size(); ++i) {
        const Rect& glass = glasses[i];
        const bool on = at.x >= glass.x && at.x < glass.x + glass.width && at.y >= glass.y && at.y < glass.y + glass.height;
        if (glass.width > 0.0 && (phase != PointerPhase::Down || (on && visibility_.Shown()))) glass_[i].Pointer(phase, at, glass);
    }
    // The menu that opened takes the rest of the press.
    if (phase == PointerPhase::Down && menus_->Open()) {
        targets_.Pointer(PointerPhase::Cancel, at);
        glass_[4].Pointer(PointerPhase::Cancel, at, layout_.auxiliary);
    }
    Follow(now);
}

void TvControls::Told(int id, PointerPhase phase, Point at, bool inside) {
    if (phase == PointerPhase::Down) press_ = static_cast<Control>(id), Press(at);
    else if (press_ && phase == PointerPhase::Drag) Drag(at);
    else if (press_ && (phase == PointerPhase::Up || phase == PointerPhase::Cancel)) End(phase == PointerPhase::Up && inside);
}

void TvControls::Press(Point at) {
    const Control control = *press_;
    // A knob is held where it was caught; elsewhere on its bar it comes to the pointer by its middle.
    const auto grab = [&](const Rect& knob) {
        const bool on = at.x >= knob.x && at.x < knob.x + knob.width && at.y >= knob.y && at.y < knob.y + knob.height;
        grab_ = on ? at.x - knob.x : knob.width * 0.5;
        Drag(at);
    };
    if (control == Timeline) {
        scrubbing_.To(1.0, Now());
        grab(layout_.thumb);
    } else if (control == Volume) {
        media_->SetMuted(false);
        grab(layout_.volumeThumb);
    } else if (control == AudioItem || control == SubtitlesItem || control == SpeedItem) {
        // A menu opens at the press; the release may choose in it.
        press_.reset();
        OpenItem(control, true);
    } else if (control >= SkipBack && control <= SkipForward) {
        buttons_[control - SkipBack].Depress(true);
    }
}

void TvControls::Drag(Point at) {
    if (*press_ == Timeline) {
        scrub_ = C::TvSliderValue(layout_.bar, at.x, grab_);
        media_->Seek(*scrub_ * media_->Duration());
    } else if (*press_ == Volume) {
        media_->SetVolume(C::TvSliderValue(layout_.volumeSlider, at.x, grab_));
    }
}

void TvControls::End(bool act) {
    const Control control = *std::exchange(press_, std::nullopt);
    if (control >= SkipBack && control <= SkipForward) buttons_[control - SkipBack].Depress(false);
    if (control == Timeline) scrub_.reset(), scrubbing_.To(0.0, Now());
    if (!act) return;
    if (control == ChaptersItem) OpenChapters();
    if (control == Play) media_->SetPaused(!media_->Paused());
    if (control == SkipBack) Skip(-1.0);
    if (control == SkipForward) Skip(1.0);
    if (control == FullScreenItem && host_ != nullptr) host_->ToggleFullScreen();
    if (control == Mute) {
        media_->SetMuted(!media_->Muted());
        visibility_.Show(Now(), !media_->Paused());   // the click restarts the timer
    }
}

void TvControls::Skip(double direction) { media_->Seek(std::clamp(media_->Position() + direction * C::TvSkipSeconds, 0.0, media_->Duration())); }

void TvControls::OpenItem(Control item, bool pressed) {
    const auto track = [media = media_](std::size_t index) { media->SetSoundTrack(index); };
    const auto speed = [media = media_](double rate) { media->SetRate(rate); };
    const auto subtitles = [media = media_](std::optional<std::size_t> index) { media->SetSubtitles(index); };
    const bool full = layout_.description.auxiliaryFull;
    if (!full || (item == AudioItem && layout_.audioItem.width <= 0.0) || (item == SubtitlesItem && layout_.subtitlesItem.width <= 0.0)) item = SpeedItem;
    const Rect rest = ItemFrame(layout_.speedItem);
    C::MenuRequest request = !full                 ? C::TvMoreMenu(SoundTrackNames(*media_), media_->HeardSoundTrack(), media_->Rate(), rest, track, speed, SubtitleChoicesOf(*media_), subtitles)
                             : item == AudioItem     ? C::TvAudioMenu(SoundTrackNames(*media_), media_->HeardSoundTrack(), ItemFrame(layout_.audioItem), track)
                             : item == SubtitlesItem ? C::TvSubtitlesMenu(SubtitleChoicesOf(*media_), ItemFrame(layout_.subtitlesItem), subtitles)
                                                     : C::TvSpeedMenu(media_->Rate(), rest, speed);
    ArrangeLanguages(request.items, *media_);
    request.pressed = pressed;
    request.closed = [this] {
        if (host_ != nullptr) host_->RequestFrame();   // the item lets go though the film is paused
    };
    open_ = item;
    menus_->Ask(std::move(request));
}

void TvControls::OpenChapters() {
    if (host_ == nullptr || !measure_ || layout_.chaptersItem.width <= 0.0) return;
    chapters_.Show(*host_, ItemFrame(layout_.chaptersItem), *measure_, [this] {
        if (host_ != nullptr) host_->RequestFrame();
    });
}

bool TvControls::Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    using Runtime::Key;
    // The keys are taken with no modifier held.
    if (modifiers.option || modifiers.shift || modifiers.control) return false;
    if (key != Key::Space && key != Key::Left && key != Key::Right) return false;
    if (phase != Runtime::KeyPhase::Down) return true;
    if (key == Key::Space) media_->SetPaused(!media_->Paused());
    else Skip(key == Key::Left ? -1.0 : 1.0);
    visibility_.Show(Now(), !media_->Paused());
    return true;
}

bool TvControls::Moving() const {
    const double now = Now();
    return shown_.Moving(now) || (shown_.Value(now) > 0.5) != visibility_.Shown() || scrubbing_.Moving(now) || panel_ || knobs_[0].NeedsFrame() || knobs_[1].NeedsFrame() ||
           (open_ && !menus_->Open()) || std::ranges::any_of(fills_, [now](const Ramp& fill) { return fill.Moving(now); }) ||
           std::ranges::any_of(buttons_, [](const Button& button) { return !button.scale.Settled(); }) ||
           std::ranges::any_of(glass_, [](const C::GlassInteraction& glass) { return glass.NeedsFrame(); });
}

std::optional<double> TvControls::Wake() const {
    if (const std::optional<double> deadline = visibility_.Deadline()) return std::max(*deadline - Now(), 0.0);
    return std::nullopt;
}

std::optional<Style::Pointed> TvControls::OnTimeline() const {
    const Rect& bar = layout_.bar;
    const double knob = layout_.thumb.width;
    if (!visibility_.Shown() || layout_.bar.width <= 0.0 || (!scrub_ && (press_ || menus_->Open() || targets_.Hovered() != Timeline))) return std::nullopt;
    // A press would bring the knob's middle there.
    const double value = scrub_ ? *scrub_ : C::TvSliderValue(bar, pointer_, knob * 0.5);
    return Pointed{{bar.x + knob * 0.5 + value * (bar.width - knob), layout_.timeline.y}, value};
}

C::TvControlsModel TvControls::Model(double now) const {
    C::TvControlsModel model;
    model.playing = !media_->Paused();
    model.value = scrub_ ? *scrub_ : Played();
    model.length = media_->Duration();
    model.opacity = shown_.Value(now);
    model.scrubbing = scrubbing_.Value(now);
    model.knobPressed[0] = press_ == Timeline, model.knobPressed[1] = press_ == Volume;
    model.knobPose[0] = poses_[0], model.knobPose[1] = poses_[1];
    model.fullScreen = FullScreen();
    model.top = Top();
    model.sound = media_->HasSound();
    model.volume = media_->Volume(), model.muted = media_->Muted();
    for (int i = 0; i < 3; ++i) model.pressedScale[i] = buttons_[i].scale.Value();
    for (int i = 0; i < 5; ++i) model.flex[i] = glass_[i].Flex(), model.glow[i] = glass_[i].Glow();
    for (std::size_t i = 0; i < fills_.size(); ++i) model.itemFill[i] = fills_[i].Value(now);
    model.chapters = !media_->Chapters().empty();
    model.tracks = !media_->SoundTracks().empty();
    model.subtitles = !media_->SubtitleTracks().empty();
    model.title = media_->Title();
    return model;
}

} // namespace Lumen

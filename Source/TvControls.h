#pragma once

// The TV app's player controls over the film (Glassier's TvPlayerControls): the pointer and the keys to the film, the buttons'
// press springs, the fade.

#include "Media/ChapterPictures.h"
#include "Captions.h"
#include "Media/Media.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/MenuOverlay.h>
#include <Glassier/Platform/MenuHost.h>
#include <Glassier/Platform/PopoverHost.h>
#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/Components/ScrollIndicator.h>
#include <Glassier/Components/ScrollPhysics.h>
#include <Glassier/Components/TvPlayerControls.h>
#include <Glassier/Platform/WindowHost.h>
#include <Glassier/Platform/WindowRenderer.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/Spring.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Lumen {

class TvControls {
public:
    TvControls(std::shared_ptr<Media> media, std::filesystem::path assets) : media_(std::move(media)), assets_(std::move(assets)) {}

    std::span<Glassier::Render::Layer* const> Update(Glassier::Platform::WindowRenderer& renderer, Glassier::Size body, double scale, Glassier::Appearance appearance,
                                                     std::string* error) {
        using namespace Glassier;
        if (!layers_) {
            layers_ = std::make_unique<Components::ControlLayers>();
            if (!layers_->SetFonts(renderer.Context(), Asset::SystemFont(assets_), assets_, error)) return {};
            measure_ = Components::MakeSystemLabelMeasure(Asset::SystemFont(assets_), error, assets_);
            if (!measure_) return {};
            menus_ = std::make_unique<Components::MenuOverlay>();
            if (!menus_->Prepare(renderer.Context(), Asset::SystemFont(assets_), assets_, error)) return {};
        }
        appearance_ = appearance;
        const double now = Now();
        if (askedMenu_ > 0 && layout_.auxiliary.width > 0.0) AskMenu(askedMenu_), asked_->pressed = false, askedMenu_ = 0;
        if (asked_ && popupFlags_) Popup();
        // Asked by the flag, it opens once the film is on the window: what is behind it is read then.
        // A chapter's picture came: the open list shows it.
        if (pictures_ && ChaptersOpen() && picturesShown_ != pictures_->Count()) TakePictures(), popover_->Invalidate();
        if (chaptersAsked_ > 0 && layout_.chaptersItem.width > 0.0 && --chaptersAsked_ == 0) OpenChapters();
        if (asked_) {
            menus_->Show(std::move(*asked_), *measure_, {0.0, 0.0, body.width, body.height}, appearance, scale, now);
            asked_.reset();
        }
        menus_->Step(now);
        // The controls stay while their menu is open.
        if (open_ != MenuOpen()) open_ = MenuOpen(), visibility_.SetHeld(held_ || open_ || over_, now);
        if (const bool menu = MenuOpen() && !ChaptersOpen(); menuOpen_ != menu) menuOpen_ = menu, (menu_ > 0 ? SetFill(menu_, menu ? Glassier::Components::TvItemPressedFill : 0.0, now) : void());
        visibility_.SetPlaying(!media_->Paused(), now);
        visibility_.Advance(now);
        if (shown_ != visibility_.Shown()) opacityFrom_ = Opacity(now), shown_ = visibility_.Shown(), shownAt_ = now;
        const double step = last_ ? std::clamp(now - *last_, 0.0, 0.1) : 0.0;
        last_ = now;
        for (Button& button : buttons_) button.scale.Advance(step), button.tint.Advance(step);
        // The sliders' knobs: glass and grown while held, on their own motion.
        const Rect knobs[2] = {layout_.thumb, layout_.volumeThumb};
        const bool held[2] = {press_ == Press::Timeline, press_ == Press::Volume};
        for (int i = 0; i < 2; ++i) poses_[i] = knobs[i].width > 0.0 ? knobs_[i].Step(Components::TvKnobInput(knobs[i], held[i]), now) : Components::SliderKnobPose{};
        const Components::TvControlsScene scene = Components::MakeTvControls(Model(now), body, scale, measure_.get());
        layout_ = scene.layout;
        layers_->Update(renderer.Layers(), scene.parts, scene.glasses, body, scale);
        menus_->Update(renderer.Layers(), body, scale);
        order_ = {&layers_->Root(), &menus_->Root()};
        return order_;
    }
    void Release() {
        if (menus_) menus_->Release();
        if (popups_) popups_->Release();
        if (popover_) popover_->Release();
        chapterLayers_.reset();
        pictures_.reset(), popover_.reset(), popups_.reset(), menus_.reset(), layers_.reset(), measure_.reset();
    }
    void AskSpeeds() { askedMenu_ = 2; }
    void AskSubtitles() { askedMenu_ = 4; }
    // What the TV app keeps free under the subtitles (verticalLegibleContentInsets), more while the controls show.
    double CaptionInset() const { return visibility_.Shown() ? 66.0 : 30.0; }
    // A menu asked by a flag opens in its own windows too, for a check.
    void PopupFlags() { popupFlags_ = true; }
    // A menu of the window's own (the context menu), shown over the controls.
    void Ask(Glassier::Components::MenuRequest request) {
        const bool pressed = request.pressed;
        asked_ = std::move(request), menu_ = 0;
        if (pressed) Popup();
    }
    void AskTracks() { askedMenu_ = 1; }
    // The chapters popover opened without the pointer, for a capture.
    void AskChapters() { chaptersAsked_ = 40; }
    // A row of the open list as the pointer over it shows, for a capture.
    void HoverChapter(int row) { chaptersFlagHover_ = row; }
    // The pictures the chapters' list shows beside the titles.
    void SetChapterPictures(std::shared_ptr<ChapterPictures> pictures) { pictures_ = std::move(pictures); }
    // The open list scrolled by a wheel's lines, for a capture.
    void ScrollChapters(double lines) { chaptersFlagLines_ = lines; }
    // The timeline held as a scrub holds it, for a capture.
    void HoldScrub() { press_ = Press::Timeline, scrubFrom_ = 1.0, scrubTo_ = 1.0, Hold(); }
    void SetHost(Glassier::Platform::WindowHost* host) { host_ = host; }
    void SetTitleBar(double height) { titleBar_ = height; }
    void Hold() { held_ = true, visibility_.SetHeld(true, Now()); }

    bool Pointer(const Glassier::Platform::PointerEvent& event) {
        const bool taken = Handle(event);
        Popup();   // a menu asked by the pointer opens in its own windows
        return taken;
    }

private:
    bool Handle(const Glassier::Platform::PointerEvent& event) {
        using Type = Glassier::Platform::PointerEvent::Type;
        namespace C = Glassier::Components;
        const double now = Now();
        const Glassier::Point at = event.position;
        const Glassier::Runtime::PointerPhase phase = phases_.Of(event);
        // An open menu takes every event.
        if (menus_ && menus_->Open()) {
            menus_->OnPointer(phase, at, now);
            return true;
        }
        if (event.type == Type::Leave || event.type == Type::Cancel) {
            if (event.type == Type::Cancel) EndPress(at, false);
            visibility_.PointerExited();
            Hover(std::nullopt, now);
            return true;
        }
        const bool was = visibility_.Shown();
        visibility_.PointerMoved(at, now, !media_->Paused());
        Hover(at, now);
        if (event.type == Type::Down && event.button == 0 && was) {
            if (In(layout_.thumb, at) || In(layout_.bar, at)) {
                press_ = Press::Timeline, grab_ = In(layout_.thumb, at) ? at.x - layout_.thumb.x : layout_.thumb.width * 0.5;
                visibility_.SetHeld(true, now);   // no timer while the timeline is scrubbed
                scrubFrom_ = Scrubbing(now), scrubTo_ = 1.0, scrubAt_ = now;
                Scrub(at);
            } else if (In(layout_.volumeThumb, at) || In(layout_.volumeSlider, at)) {
                press_ = Press::Volume, grab_ = In(layout_.volumeThumb, at) ? at.x - layout_.volumeThumb.x : layout_.volumeThumb.width * 0.5;
                media_->SetMuted(false);
                media_->SetVolume(C::TvSliderValue(layout_.volumeSlider, at.x, grab_));
            } else if (In(layout_.volumeSymbol, at)) {
                press_ = Press::Mute;
            } else if (InCircle(layout_.displayMode, at)) {
                press_ = Press::FullScreen, SetFill(0, C::TvItemPressedFill, now);
            } else if (layout_.chaptersItem.width > 0.0 && In(C::TvItemHoverFrame(layout_.chaptersItem, layout_.auxiliary.height), at)) {
                press_ = Press::Chapters, SetFill(3, C::TvItemPressedFill, now);
            } else if (In(Glassier::Components::TvItemHoverFrame(layout_.audioItem, layout_.auxiliary.height), at) && layout_.audioItem.width > 0.0) {
                // A menu opens at the press; the release may choose in it.
                AskMenu(1);
            } else if (layout_.subtitlesItem.width > 0.0 && In(C::TvItemHoverFrame(layout_.subtitlesItem, layout_.auxiliary.height), at)) {
                AskMenu(4);
            } else if (In(layout_.auxiliary, at)) {
                AskMenu(2);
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

public:
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase, Glassier::Runtime::KeyModifiers modifiers) {
        using Glassier::Runtime::Key;
        const bool down = phase == Glassier::Runtime::KeyPhase::Down;
        if (menus_ && menus_->Open()) {
            menus_->OnKey(key, phase, Now());
            return true;
        }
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
        if (asked_.has_value() || (menus_ && menus_->NeedsFrame())) return true;
        if (knobs_[0].NeedsFrame() || knobs_[1].NeedsFrame()) return true;
        if (now - scrubAt_ < Glassier::Components::TvScrubFadeDuration) return true;
        for (const Fill& fill : fills_)
            if (now - fill.at < Glassier::Components::TvItemFillDuration) return true;
        for (const Button& button : buttons_)
            if (!button.scale.Settled() || !button.tint.Settled()) return true;
        return false;
    }
    std::optional<double> Wake() const {
        if (const std::optional<double> deadline = visibility_.Deadline()) return std::max(*deadline - Now(), 0.0);
        return std::nullopt;
    }

private:
    enum class Press { None, Play, Back, Forward, Timeline, Volume, Mute, FullScreen, Chapters };
    // A transport button's two states, each on its spring: the scale's release bounces, the tint's does not.
    struct Button {
        Glassier::Runtime::Spring scale{{Glassier::Components::TvPressDuration, 1.0}, 0.0};
        Glassier::Runtime::Spring tint{{Glassier::Components::TvPressDuration, 1.0}, 0.0};
    };

    // A toolbar item's white: from one opacity to another on easeInOut.
    struct Fill {
        double from = 0.0, to = 0.0, at = -1.0;
        double Value(double now) const {
            namespace C = Glassier::Components;
            return from + (to - from) * std::clamp(C::TimingFunctionAt(C::EaseInEaseOutPoints, now - at, C::TvItemFillDuration), 0.0, 1.0);
        }
    };
    void SetFill(int index, double to, double now) {
        Fill& fill = fills_[index];
        if (fill.to == to) return;
        fill = {fill.Value(now), to, now};
    }
    // The pointer over the items: 0.1 of white on the one under it, none on the others; a pressed or open one keeps its own.
    void Hover(std::optional<Glassier::Point> at, double now) {
        namespace C = Glassier::Components;
        const bool shown = at && visibility_.Shown();
        const bool audio = shown && layout_.audioItem.width > 0.0 && In(C::TvItemHoverFrame(layout_.audioItem, layout_.auxiliary.height), *at);
        const bool chapters = shown && layout_.chaptersItem.width > 0.0 && In(C::TvItemHoverFrame(layout_.chaptersItem, layout_.auxiliary.height), *at);
        const bool subtitles = shown && layout_.subtitlesItem.width > 0.0 && In(C::TvItemHoverFrame(layout_.subtitlesItem, layout_.auxiliary.height), *at);
        const bool over[5] = {shown && InCircle(layout_.displayMode, *at), audio, shown && !audio && !chapters && !subtitles && In(layout_.auxiliary, *at), chapters, subtitles};
        if (press_ != Press::FullScreen) SetFill(0, over[0] ? C::TvItemHoverFill : 0.0, now);
        if (press_ != Press::Chapters && !ChaptersOpen()) SetFill(3, chapters ? C::TvItemHoverFill : 0.0, now);
        for (const int i : {1, 2, 4})
            if (!((open_ || asked_) && menu_ == i)) SetFill(i, over[i] ? C::TvItemHoverFill : 0.0, now);
        // The pointer over the upper HUD's controls holds the controls up; leaving them starts the timer again.
        const bool upper = at && visibility_.Shown() && (In(layout_.displayMode, *at) || In(layout_.volume, *at));
        if (upper != over_) over_ = upper, visibility_.SetHeld(held_ || over_ || open_ || press_ == Press::Timeline, now);
    }
    double Scrubbing(double now) const {
        namespace C = Glassier::Components;
        return scrubFrom_ + (scrubTo_ - scrubFrom_) * std::clamp(C::TimingFunctionAt(C::EaseInEaseOutPoints, now - scrubAt_, C::TvScrubFadeDuration), 0.0, 1.0);
    }
    void AskMenu(int item) {
        namespace C = Glassier::Components;
        const auto track = [media = media_](std::size_t index) { media->SetSoundTrack(index); };
        const auto speed = [media = media_](double rate) { media->SetRate(rate); };
        const auto subtitles = [media = media_](std::optional<std::size_t> index) { media->SetSubtitles(index); };
        menu_ = item == 1 && layout_.audioItem.width > 0.0 ? 1 : item == 4 && layout_.subtitlesItem.width > 0.0 ? 4 : 2;
        const Glassier::Rect audio = C::TvItemHoverFrame(layout_.audioItem, layout_.auxiliary.height), rest = C::TvItemHoverFrame(layout_.speedItem, layout_.auxiliary.height);
        if (!layout_.description.auxiliaryFull) asked_ = C::TvMoreMenu(SoundTrackNames(*media_), media_->HeardSoundTrack(), media_->Rate(), rest, track, speed, SubtitleChoicesOf(*media_), subtitles);
        else if (menu_ == 1) asked_ = C::TvAudioMenu(SoundTrackNames(*media_), media_->HeardSoundTrack(), audio, track);
        else if (menu_ == 4) asked_ = C::TvSubtitlesMenu(SubtitleChoicesOf(*media_), C::TvItemHoverFrame(layout_.subtitlesItem, layout_.auxiliary.height), subtitles);
        else asked_ = C::TvSpeedMenu(media_->Rate(), rest, speed);
    }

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
        if (press == Press::FullScreen) SetFill(0, act && InCircle(layout_.displayMode, at) ? Glassier::Components::TvItemHoverFill : 0.0, Now());
        if (press == Press::Chapters) {
            const bool inside = In(Glassier::Components::TvItemHoverFrame(layout_.chaptersItem, layout_.auxiliary.height), at);
            SetFill(3, act && inside ? Glassier::Components::TvItemHoverFill : 0.0, Now());
            if (act && inside) OpenChapters();
            return;
        }
        if (press == Press::Play) Depress(1, false);
        if (press == Press::Back) Depress(0, false);
        if (press == Press::Forward) Depress(2, false);
        if (press == Press::Timeline) {
            scrub_.reset();
            scrubFrom_ = Scrubbing(Now()), scrubTo_ = 0.0, scrubAt_ = Now();
            visibility_.SetHeld(held_ || over_, Now());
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
            visibility_.Show(Now(), !media_->Paused());   // the click restarts the timer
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
        model.scrubbing = Scrubbing(now);
        model.knobPressed[0] = press_ == Press::Timeline, model.knobPressed[1] = press_ == Press::Volume;
        model.knobPose[0] = poses_[0], model.knobPose[1] = poses_[1];
        model.fullScreen = host_ != nullptr && host_->IsFullScreen();
        model.top = model.fullScreen ? 0.0 : titleBar_;
        model.sound = media_->HasSound();
        model.volume = media_->Volume(), model.muted = media_->Muted();
        for (int i = 0; i < 3; ++i) model.pressedScale[i] = buttons_[i].scale.Value(), model.pressedTint[i] = std::clamp(buttons_[i].tint.Value(), 0.0, 1.0);
        for (int i = 0; i < 5; ++i) model.itemFill[i] = fills_[i].Value(now);
        model.chapters = !media_->Chapters().empty();
        model.tracks = !media_->SoundTracks().empty();
        model.subtitles = !media_->SubtitleTracks().empty();
        model.title = media_->Title();
        return model;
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
    // ChaptersMenuButton's popover: it points at the item's top middle, so it stands over the item; a click on a chapter seeks to
    // its start (whole seconds, as Duration.components.seconds gives them) and closes it.
    void OpenChapters() {
        namespace C = Glassier::Components;
        if (host_ == nullptr || !measure_ || ChaptersOpen()) return;
        chapters_.clear();
        for (const Chapter& chapter : media_->Chapters()) chapters_.push_back({chapter.title, chapter.start});
        if (chapters_.empty()) return;
        if (!popover_) popover_ = std::make_unique<Glassier::Platform::PopoverHost>(*host_);
        chaptersLayout_ = C::LayoutTvChapters(chapters_, *measure_, host_->Scale());
        chaptersScroll_ = {}, chaptersFade_ = {}, chaptersHover_ = -1, chaptersPress_ = -1;
        chaptersScroll_.SetGeometry(chaptersLayout_.list.height, chaptersLayout_.rowsHeight);
        if (chaptersFlagLines_ != 0.0) chaptersScroll_.ScrollLines(chaptersFlagLines_), chaptersFade_.Scrolled(Now());
        TakePictures();
        chaptersHover_ = chaptersFlagHover_;
        Glassier::Platform::PopoverRequest request;
        request.positioning = C::TvItemHoverFrame(layout_.chaptersItem, layout_.auxiliary.height);
        request.content = chaptersLayout_.content;
        request.preferred = Glassier::Material::PopoverEdge::Bottom;
        request.layers = [this](Glassier::Platform::WindowRenderer& to, const Glassier::Rect& content, Glassier::Appearance scheme, double scale,
                                std::string* error) -> Glassier::Render::Layer* {
            if (!chapterLayers_) {
                chapterLayers_ = std::make_unique<C::ControlLayers>();
                if (!chapterLayers_->SetFonts(to.Context(), Glassier::Asset::SystemFont(assets_), assets_, error)) return nullptr;
            }
            const double now = Now();
            chaptersScroll_.SetPointsPerPixel(1.0 / scale), chaptersScroll_.Advance(now);
            std::vector<C::ControlOverlay> parts =
                C::TvChaptersParts(chapters_, chaptersLayout_, {content.x, content.y}, ChapterScroll(scale), -1, scheme, *measure_, scale);
            // The row under the pointer, Lumen's own look in place of the library's square fill: the accent colour in a continuous
            // rounded rectangle 4 about the label (concentric with the thumbnail's corners of 8), its texts white.
            if (chaptersHover_ >= 0) {
                constexpr double kAbout = 4.0, kCorner = 12.0;
                const Glassier::Rect label = C::TvChapterLabelFrame(chaptersLayout_, static_cast<std::size_t>(chaptersHover_), {content.x, content.y}, ChapterScroll(scale));
                const Glassier::Rect& in = chaptersLayout_.list;
                for (C::ControlOverlay& part : parts)
                    if (!part.text.empty() && part.frame.y >= label.y && part.frame.y < label.y + label.height) part.color = {1.0f, 1.0f, 1.0f, part.color.a};
                C::ControlOverlay fill;
                fill.frame = {label.x - kAbout, label.y - kAbout, label.width + 2.0 * kAbout, label.height + 2.0 * kAbout};
                fill.cornerRadius = kCorner, fill.continuous = true;
                fill.color = C::AccentColor(scheme);
                fill.clip = Glassier::Rect{content.x + in.x - kAbout, content.y + in.y, in.width + 2.0 * kAbout, in.height};
                parts.insert(parts.begin(), std::move(fill));
            }
            // The list's overlay scroller while it shows.
            const Glassier::Rect& list = chaptersLayout_.list;
            const C::ScrollIndicatorKnob knob = C::ScrollIndicatorOf({list.height, chaptersLayout_.rowsHeight, chaptersScroll_.Offset(), 0.0, 0.0});
            if (const double alpha = chaptersFade_.Animating(now) ? chaptersFade_.Alpha(now) : 0.0; knob.visible && alpha > 0.0) {
                C::ControlOverlay part;
                part.frame = {content.x + list.x + list.width - knob.rightInset - knob.width, content.y + list.y + knob.y, knob.width, knob.length};
                part.cornerRadius = knob.width * 0.5, part.continuous = true;
                part.color = C::ScrollIndicatorKnobColor(scheme), part.opacity = alpha;
                parts.push_back(std::move(part));
            }
            chapterLayers_->Update(to.Layers(), parts, {}, {content.x * 2.0 + content.width, content.y * 2.0 + content.height}, scale);
            return &chapterLayers_->Root();
        };
        request.pointer = [this](const Glassier::Platform::PointerEvent& event) {
            using Type = Glassier::Platform::PointerEvent::Type;
            const int row = event.type == Type::Leave || event.type == Type::Cancel ? -1 : C::TvChapterAt(chaptersLayout_, chapters_.size(), event.position, ChapterScroll(host_->Scale()));
            if (event.type == Type::Down && event.button == 0) chaptersPress_ = row;
            if (event.type == Type::Up && event.button == 0) {
                const int pressed = std::exchange(chaptersPress_, -1);
                if (row >= 0 && row == pressed) {
                    media_->Seek(std::floor(chapters_[static_cast<std::size_t>(row)].start));
                    popover_->Close();
                    return;
                }
            }
            if (row != chaptersHover_) chaptersHover_ = row, popover_->Invalidate();
        };
        // The wheel scrolls the list as a scroll view takes its lines.
        request.wheel = [this](Glassier::Point at, double lines) {
            chaptersScroll_.ScrollLines(lines), chaptersFade_.Scrolled(Now());
            chaptersHover_ = C::TvChapterAt(chaptersLayout_, chapters_.size(), at, ChapterScroll(host_->Scale()));
            popover_->Invalidate();
        };
        request.moving = [this] { return chaptersScroll_.Animating() || chaptersFade_.Animating(Now()); };
        request.closed = [this] { SetFill(3, 0.0, Now()); };
        std::string failure;
        if (!popover_->Show(std::move(request), appearance_, [](const std::function<void()>& run) { run(); }, &failure))
            std::fprintf(stderr, "Lumen: the chapters popover did not open: %s\n", failure.c_str());
        else SetFill(3, C::TvItemPressedFill, Now());
    }
    bool ChaptersOpen() const { return popover_ && popover_->Open(); }
    std::unique_ptr<Glassier::Platform::PopoverHost> popover_;
    std::unique_ptr<Glassier::Components::ControlLayers> chapterLayers_;
    std::vector<Glassier::Components::TvChapter> chapters_;
    Glassier::Components::TvChaptersLayout chaptersLayout_;
    // The pictures decoded by now put on the chapters.
    void TakePictures() {
        if (!pictures_) return;
        picturesShown_ = pictures_->Count();
        for (std::size_t i = 0; i < chapters_.size(); ++i)
            if (!chapters_[i].image) chapters_[i].image = pictures_->At(i), chapters_[i].imageKey = "chapter " + std::to_string(i);
    }
    // Where the list is drawn: the scroll's position at whole pixels.
    double ChapterScroll(double scale) const { return std::round(chaptersScroll_.Position() * scale) / scale; }
    std::shared_ptr<ChapterPictures> pictures_;
    std::size_t picturesShown_ = 0;
    double chaptersFlagLines_ = 0.0;
    int chaptersFlagHover_ = -1;
    Glassier::Components::ScrollPhysics chaptersScroll_;
    Glassier::Components::ScrollIndicatorFade chaptersFade_;
    int chaptersHover_ = -1, chaptersPress_ = -1;
    int chaptersAsked_ = 0;   // frames until the popover asked by the flag opens
    bool menuOpen_ = false;
    bool popupFlags_ = false;
    bool MenuOpen() const { return (menus_ && menus_->Open()) || (popups_ && popups_->Open()) || ChaptersOpen(); }
    std::unique_ptr<Glassier::Platform::MenuHost> popups_;
    Glassier::Appearance appearance_ = Glassier::Appearance::Dark;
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
    bool shown_ = false, held_ = false, open_ = false;
    Fill fills_[5];   // the full screen item, the audio one, the speed one (or More), the chapters one, the subtitles one
    int menu_ = 2;   // the item whose menu is asked or open, by its fill: the audio one, the speed one (or More) or the subtitles one
    int askedMenu_ = 0;   // the one a flag asked for
    Glassier::Components::SliderKnobMotion knobs_[2];
    Glassier::Components::SliderKnobPose poses_[2];
    bool over_ = false;
    double scrubFrom_ = 0.0, scrubTo_ = 0.0, scrubAt_ = -1.0;
    std::unique_ptr<Glassier::Components::MenuOverlay> menus_;
    std::optional<Glassier::Components::MenuRequest> asked_;
    Glassier::Platform::PressPhases phases_;
    double shownAt_ = -1.0, opacityFrom_ = 0.0;
    Glassier::Platform::WindowHost* host_ = nullptr;
    double titleBar_ = 0.0;
};

} // namespace Lumen

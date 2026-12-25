#pragma once

// A style of the player's controls over the film: what AVKit's and the TV app's have in common.
#include "Controls/Menus.h"
#include "Controls/Targets.h"
#include "Media/Media.h"

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Platform/WindowHost.h>
#include <Glassier/Platform/WindowRenderer.h>
#include <Glassier/Runtime/Input.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Lumen {

// What a control opens.
enum class Panel { Speeds, Subtitles, Tracks, Chapters };

// The window a frame is drawn for.
struct Stage {
    Glassier::Platform::WindowRenderer& renderer;
    Glassier::Size body;
    double scale = 1.0;
    double now = 0.0;
};

class Style {
public:
    Style(std::shared_ptr<Media> media, std::shared_ptr<Menus> menus, std::filesystem::path assets);
    virtual ~Style() = default;
    Style(const Style&) = delete;
    Style& operator=(const Style&) = delete;

    // The controls as they are now, their layers added to `order`, bottom first.
    virtual bool Update(const Stage& stage, std::vector<Glassier::Render::Layer*>& order, std::string* error) = 0;
    virtual void Release();
    virtual void SetHost(Glassier::Platform::WindowHost* host) { host_ = host; }
    // The safe area's top: the title bar's height in a window, none in full screen.
    void SetTitleBar(double height) { titleBar_ = height; }

    virtual void Pointer(Glassier::Runtime::PointerPhase phase, Glassier::Point at) = 0;
    // True when the key was taken.
    virtual bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase, Glassier::Runtime::KeyModifiers modifiers) = 0;
    // Whether the controls still move, and the seconds until they next change without an event.
    virtual bool Moving() const = 0;
    virtual std::optional<double> Wake() const = 0;
    // What the subtitles keep free at the bottom.
    virtual double CaptionInset() const { return 0.0; }
    // Whether the controls are there now.
    virtual bool Shown() const = 0;
    // How much of them is, 0 to 1, while they come and go; the window's own buttons go with them.
    virtual double Reveal() const = 0;
    // Where the pointer is on the timeline, or the knob it holds: over the bar, and the part of the film there, 0 to 1.
    struct Pointed {
        Glassier::Point at;
        double value = 0.0;
    };
    virtual std::optional<Pointed> OnTimeline() const = 0;
    // What a card at the bottom's trailing end keeps free under it, for the bars.
    virtual double CardInset() const { return 72.0; }

    // The controls held shown, and one of the panels opened by no pointer (a check).
    virtual void Hold() { held_ = true; }
    void OpenPanel(Panel panel) { panel_ = panel; }

protected:
    bool Prepare(Glassier::Platform::WindowRenderer& renderer, std::string* error);
    std::unique_ptr<Glassier::Components::ControlLayers> MakeLayers(Glassier::Platform::WindowRenderer& renderer, std::string* error) const;
    // A control told of the pointer.
    virtual void Told(int id, Glassier::Runtime::PointerPhase phase, Glassier::Point at, bool inside) = 0;
    // The played part, 0 to 1.
    double Played() const;
    bool FullScreen() const { return host_ != nullptr && host_->IsFullScreen(); }
    // The window's own buttons, where the pointer rests as on a control; empty in full screen, where they come with their bar.
    Glassier::Rect WindowButtons() const;
    double Top() const { return FullScreen() ? 0.0 : titleBar_; }

    std::shared_ptr<Media> media_;
    std::shared_ptr<Menus> menus_;
    std::filesystem::path assets_;
    std::unique_ptr<Glassier::Components::ControlLayers> layers_;
    std::unique_ptr<Glassier::Components::LabelMeasure> measure_;
    Targets targets_;
    Glassier::Platform::WindowHost* host_ = nullptr;
    double titleBar_ = 0.0;
    double pointer_ = 0.0;         // where it last was, from the window's left
    double grab_ = 0.0;            // where a slider's knob is held, from its left
    std::optional<double> scrub_;  // the played part a held timeline shows
    std::optional<Panel> panel_;
    bool held_ = false;
};

} // namespace Lumen

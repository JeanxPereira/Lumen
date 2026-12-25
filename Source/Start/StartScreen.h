#pragma once

// What the player shows without a film: those left in the middle, in one of three compositions the person chooses in the settings.
#include "Controls/Style.h"
#include "Library.h"
#include "Media/Stills.h"
#include "Start/StartLayout.h"

#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Platform/WindowHost.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Types.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Lumen {

struct StartModel;

class StartScreen {
public:
    struct Actions {
        std::function<void(const Seen&)> open;                    // a film chosen
        std::function<void()> giveUp;                             // an add-on's, no longer wanted
        std::function<void()> choose;                             // the open dialog
        std::function<void()> library;                            // the catalogue
        std::function<void()> redraw;                             // a frame wanted, from any thread
    };
    StartScreen(std::filesystem::path assets, Actions actions);
    ~StartScreen();
    StartScreen(const StartScreen&) = delete;
    StartScreen& operator=(const StartScreen&) = delete;

    // The films there are, the last played first.
    void Show(std::vector<Seen> films);
    // One of them, as if it were pressed.
    void Open(const std::string& key);
    // The add-on's film that was asked for is not opened any more; `why`, for the person: empty when it did open or is not wanted.
    void Refused(std::string why);
    void GiveUp();
    void SetTitleBar(double height);
    // Its layers as they are now; null and *error when they cannot be made.
    Glassier::Render::Layer* Update(const Stage& stage, StartLayout layout, std::string* error);
    void Release();

    bool Pointer(Glassier::Runtime::PointerPhase phase, const Glassier::Platform::PointerEvent& event);
    void Scroll(const Glassier::Platform::ScrollEvent& event);
    // The arrows choose a film, Return and the space bar play it.
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase);
    bool Moving() const;
    std::optional<double> Wake() const;

private:
    void AskStills(Glassier::Size body, double scale);
    void Select(std::size_t index);
    void Reveal();
    // The view described again.
    void Changed();

    std::filesystem::path assets_;
    Actions actions_;
    std::shared_ptr<StartModel> model_;
    std::unique_ptr<Glassier::Components::HostingView> view_;
    std::shared_ptr<const Glassier::Components::LabelMeasure> measure_;
    std::vector<std::string> large_;   // the keys of the large stills kept: the chosen film's and the one's before
    bool made_ = false;
    double movesUntil_ = 0.0;
    std::unique_ptr<Stills> stills_;   // last, both: their threads ask for frames
    std::unique_ptr<Stills> fetched_;  // the pictures that have to be fetched, which hold back no file's
};

} // namespace Lumen

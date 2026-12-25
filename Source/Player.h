#pragma once

// The player: a film with what stands over it (Showing.h), its menu and its settings, as a window's content. Another film takes its place in
// the same window; the library keeps where each was left.
#include "Controls/Menus.h"
#include "Library.h"
#include "Showing.h"

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Platform/WindowHost.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>
#include <GlassierApp/SettingsWindow.h>
#include <GlassierApp/Stage.h>
#include <GlassierApp/Window.h>

#include <atomic>
#include <filesystem>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace Lumen {

// Apple's files Glassier draws from; empty when they are not found.
std::filesystem::path FindAssets();
// The film a person chooses in the system's dialog, none when it is cancelled. It blocks.
std::optional<std::filesystem::path> ChooseFilm();

class Player {
public:
    // Null and *error when the film cannot be opened. `remembers`: the library is read and written.
    static std::unique_ptr<Player> Open(const std::filesystem::path& film, const std::filesystem::path& assets, bool remembers, std::string* error);
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    Glassier::Size Body() const { return showing_->Body(); }
    // What a window of it shows and takes. It lives as long as the player.
    Glassier::App::WindowContent Content();
    // The player's window until it is closed; the options' body, stage and host are the player's to fill. 0, or 1 with *error.
    int Run(Glassier::App::WindowOptions options, Glassier::App::WindowContent content, std::string* error);

    // Another film in this one's place, opened on a thread of its own while this one goes on; the last asked for wins. A file that is no
    // film is told to the person, and this one stays. Any thread.
    void Change(const std::filesystem::path& film);
    // The film's place and tracks kept now.
    void Remember();

    Media& Film() { return *showing_->media; }
    Glassier::App::Stage& Stage() { return *stage_; }
    Glassier::App::SettingsWindow& Settings() { return *settings_; }
    Glassier::Platform::WindowHost* Host() const { return host_; }
    AvControls& Av() { return showing_->av; }
    TvControls& Tv() { return showing_->tv; }
    Menus& OpenMenus() { return *menus_; }
    void SetTvStyle(bool tv) { *tvStyle_ = tv; }
    // The film's menu: what the controls do, then the files, the controls' style and the settings. `pressed`: the pointer asked for it.
    void OpenMenu(Glassier::Point at, bool pressed);

private:
    // What the threads that open films and the dialog's leave for the window's; they may outlive the player.
    struct Inbox;

    Player(std::filesystem::path assets, bool remembers);
    Style& Controls() { return *tvStyle_ ? static_cast<Style&>(showing_->tv) : showing_->av; }
    // A film with the window it is in, taken up where it was left.
    std::unique_ptr<Showing> Make(std::shared_ptr<Media> media, const std::filesystem::path& film);
    static void OpenNext(const std::shared_ptr<Inbox>& inbox, const std::filesystem::path& film);
    // The film that waits, if one does, in the place of the one under `parent`.
    void TakeNext(Glassier::Render::Layer& parent);
    void Choose();
    std::vector<Glassier::Components::MenuItem> RecentItems();
    bool Draw(Glassier::Platform::WindowRenderer& renderer, Glassier::Render::Layer& parent, Glassier::Size body, double scale, std::string* error);
    Glassier::Render::Layer* DrawDrop(Glassier::Platform::WindowRenderer& renderer, Glassier::Size body, double scale, std::string* error);
    bool Pointer(const Glassier::Platform::PointerEvent& event);
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase, Glassier::Runtime::KeyModifiers modifiers);
    bool Drop(Glassier::Platform::DropPhase phase, const std::vector<std::string>& files);
    void Release();
    void SetHost(Glassier::Platform::WindowHost* host);
    // A frame asked for, from any thread.
    void Redraw();
    // On a thread of its own while the window lives: a frame is asked for when a picture is due, not at every refresh of the display, and
    // the film's place is kept from time to time and when it is paused.
    void Pace(const std::atomic<bool>& stop);

    std::future<std::shared_ptr<void>> device_;   // the windows' device, made while the film is opened
    std::filesystem::path assets_;
    const bool remembers_;
    Library library_;
    std::shared_ptr<Inbox> inbox_;
    Glassier::Render::Layer black_;
    std::shared_ptr<Menus> menus_;
    std::unique_ptr<Showing> showing_;            // the window's thread changes it, under mutex_ for the pacing one
    std::unique_ptr<Glassier::Components::ControlLayers> drop_;
    bool dropping_ = false;                       // a film is dragged over the window
    double titleBar_ = 0.0;
    std::shared_ptr<std::atomic<bool>> tvStyle_ = std::make_shared<std::atomic<bool>>(false);   // the settings window's thread writes it too
    std::shared_ptr<Glassier::App::Stage> stage_ = std::make_shared<Glassier::App::Stage>();
    std::unique_ptr<Glassier::App::SettingsWindow> settings_;
    Glassier::Platform::PressPhases phases_;
    mutable std::mutex mutex_;
    Glassier::Platform::WindowHost* host_ = nullptr;
};

} // namespace Lumen

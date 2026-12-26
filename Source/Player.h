#pragma once

// The player: a film with what stands over it (Showing.h), its menu and its settings, as a window's content. Another film takes its place in
// the same window; the library keeps where each was left. Without a film it shows the start screen (Start/StartScreen.h).
#include "Controls/Menus.h"
#include "Controls/Ramp.h"
#include "Library.h"
#include "Photon/AddOns.h"
#include "Catalogue/CatalogueScreen.h"
#include "NetworkNote.h"
#include "Photon/FindStreams.h"
#include "Showing.h"
#include "Start/StartScreen.h"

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
#include <functional>
#include <optional>
#include <stop_token>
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
    static std::unique_ptr<Player> Open(const Place& film, const std::filesystem::path& assets, bool remembers, std::string* error);
    // Without a film: the start screen.
    static std::unique_ptr<Player> Start(const std::filesystem::path& assets, bool remembers);
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    Glassier::Size Body() const;
    // What a window of it shows and takes. It lives as long as the player.
    Glassier::App::WindowContent Content();
    // The content is under a title bar with this toolbar, whose lights it leaves room for: Run's window has one.
    void SetTitleBar(const Glassier::Window::TitlebarToolbar& toolbar);
    // The player's window until it is closed; the options' body, stage and host are the player's to fill. 0, or 1 with *error.
    int Run(Glassier::App::WindowOptions options, Glassier::App::WindowContent content, std::string* error);

    // Another film in this one's place, opened on a thread of its own while this one goes on; the last asked for wins. A file that is no
    // film is told to the person, and this one stays; `told`: as below. Any thread.
    void Change(const std::filesystem::path& film, bool told = false);
    // The same for a film an add-on lists: the add-ons are asked where it is. `told`: the catalogue, the start screen or the card of
    // the next episode says why when it does not open, else a dialog does.
    void Change(Photon::Wanted film, bool told = true);
    // And for a magnet link: a dialog says why when it does not open.
    void OpenLink(std::string magnet);
    // What is being opened is no longer wanted.
    void GiveUp();
    // The film put away and the start screen shown, at the next frame.
    void Leave();
    // The catalogue or the start screen, where no film is.
    void Browse(bool catalogue);
    // The film's place and tracks kept now.
    void Remember();

    bool HasFilm() const { return showing_ != nullptr; }
    Media& Film() { return *showing_->media; }
    Glassier::App::Stage& Theme() { return *stage_; }
    Glassier::App::SettingsWindow& Settings() { return *settings_; }
    Photon::AddOns& AddOns() { return *addOns_; }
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
    std::unique_ptr<Showing> Make(std::shared_ptr<Media> media, Place film);
    static void OpenNext(const std::shared_ptr<Inbox>& inbox, const std::filesystem::path& film, bool told = false);
    // `open` is called on the thread and gives the film with its place, or why not; `told`: the screen is told that, else a dialog says it.
    using Opens = std::function<std::shared_ptr<Media>(std::stop_token stop, Place* place, std::string* why)>;
    static void OpenNext(const std::shared_ptr<Inbox>& inbox, Opens open, bool told);
    // The film that waits, if one does, or the start screen, in the place of what is under `parent`.
    void TakeNext(Glassier::Render::Layer& parent);
    void Choose();
    void ChooseFolder();
    // The person's folders changed, from any thread.
    void ReadFolders();
    // The films played given to what is shown without one.
    void ShowFilms();
    std::vector<Glassier::Components::MenuItem> RecentItems();
    bool Draw(Glassier::Platform::WindowRenderer& renderer, Glassier::Render::Layer& parent, Glassier::Size body, double scale, std::string* error);
    bool DrawFilm(const Stage& stage, std::vector<Glassier::Render::Layer*>& order, std::string* error);
    bool DrawStart(const Stage& stage, std::vector<Glassier::Render::Layer*>& order, std::string* error);
    Glassier::Render::Layer* DrawDrop(Glassier::Platform::WindowRenderer& renderer, Glassier::Size body, double scale, std::string* error);
    bool Pointer(const Glassier::Platform::PointerEvent& event);
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase, Glassier::Runtime::KeyModifiers modifiers);
    void Scroll(const Glassier::Platform::ScrollEvent& event);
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
    std::unique_ptr<Photon::AddOns> addOns_;
    std::unique_ptr<Showing> showing_;            // null: the start screen; the window's thread changes it, under mutex_ for the pacing one
    // The window's title bar over the film: half a second on the default curve, as VideosUI.PlaybackWindow sets its titlebarAlphaValue.
    Ramp lights_{1.0, 0.5, DefaultPoints};
    NetworkNote note_;                            // over a film from the network
    std::unique_ptr<Glassier::Components::ControlLayers> drop_;
    Glassier::Rect film_;                         // where the film is in the window
    Unattended run_{0, Now()};                    // episodes that went on by themselves
    double volume_ = 1.0;                         // what the next film takes from the last
    bool muted_ = false;
    bool dropping_ = false;                       // a film is dragged over the window
    double titleBar_ = 0.0;
    std::shared_ptr<std::atomic<bool>> tvStyle_ = std::make_shared<std::atomic<bool>>(false);   // the settings window's thread writes it too
    std::shared_ptr<Glassier::App::Stage> stage_ = std::make_shared<Glassier::App::Stage>();
    std::unique_ptr<Glassier::App::SettingsWindow> settings_;
    Glassier::Platform::PressPhases phases_;
    mutable std::mutex mutex_;
    Glassier::Platform::WindowHost* host_ = nullptr;
    bool browsing_ = false;                       // without a film: the catalogue, not the start screen
    StartScreen start_;                           // last, both: their threads ask for frames
    CatalogueScreen catalogue_;
};

} // namespace Lumen

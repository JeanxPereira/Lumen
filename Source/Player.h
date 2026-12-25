#pragma once

// The player: a film, its subtitles, the controls of the style chosen over it, its menu and its settings, as a window's content.
#include "Captions.h"
#include "Controls/AvControls.h"
#include "Controls/Menus.h"
#include "Controls/TvControls.h"
#include "Media/Media.h"
#include "Video/VideoLayer.h"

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

class Player {
public:
    // Null and *error when the film cannot be opened.
    static std::unique_ptr<Player> Open(const std::filesystem::path& film, const std::filesystem::path& assets, std::string* error);
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    // The window opens at the picture's size, no larger than a body of 1280 by 720.
    Glassier::Size Body() const;
    // What a window of it shows and takes. It lives as long as the player.
    Glassier::App::WindowContent Content();
    // The player's window until it is closed; the options' body, stage and host are the player's to fill. 0, or 1 with *error.
    int Run(Glassier::App::WindowOptions options, Glassier::App::WindowContent content, std::string* error);

    Media& Film() { return *media_; }
    Glassier::App::Stage& Stage() { return *stage_; }
    Glassier::App::SettingsWindow& Settings() { return *settings_; }
    Glassier::Platform::WindowHost* Host() const { return host_; }
    AvControls& Av() { return av_; }
    TvControls& Tv() { return tv_; }
    Menus& OpenMenus() { return *menus_; }
    void SetTvStyle(bool tv) { *tvStyle_ = tv; }
    // The film's menu: what the controls do, then the controls' style and the settings. `pressed`: the pointer asked for it.
    void OpenMenu(Glassier::Point at, bool pressed);

private:
    Player(std::shared_ptr<Media> media, const std::filesystem::path& film, std::filesystem::path assets);
    Style& Controls() { return *tvStyle_ ? static_cast<Style&>(tv_) : av_; }
    bool Draw(Glassier::Platform::WindowRenderer& renderer, Glassier::Render::Layer& parent, Glassier::Size body, double scale, Glassier::Appearance appearance, std::string* error);
    bool Pointer(const Glassier::Platform::PointerEvent& event);
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase, Glassier::Runtime::KeyModifiers modifiers);
    void Release();
    void SetHost(Glassier::Platform::WindowHost* host);
    // A frame asked for, from any thread.
    void Redraw();
    // On a thread of its own while the window lives: a frame is asked for when a picture is due, not at every refresh of the display.
    void Pace(const std::atomic<bool>& stop);

    std::future<std::shared_ptr<void>> device_;   // the windows' device, made while the film is opened
    std::shared_ptr<Media> media_;
    std::filesystem::path assets_;
    VideoLayer video_;
    Glassier::Render::Layer black_;
    Captions captions_;
    std::shared_ptr<Menus> menus_;
    AvControls av_;
    TvControls tv_;
    std::shared_ptr<std::atomic<bool>> tvStyle_ = std::make_shared<std::atomic<bool>>(false);   // the settings window's thread writes it too
    std::shared_ptr<Glassier::App::Stage> stage_ = std::make_shared<Glassier::App::Stage>();
    std::unique_ptr<Glassier::App::SettingsWindow> settings_;
    Glassier::Platform::PressPhases phases_;
    std::mutex hostMutex_;
    Glassier::Platform::WindowHost* host_ = nullptr;
};

} // namespace Lumen

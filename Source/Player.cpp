#include "Player.h"

#include "Controls/Ramp.h"
#include "Media/Card.h"
#include "Media/ChapterPictures.h"
#include "Pace.h"

#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/SegmentedControl.h>
#include <Glassier/UI.h>
#include <GlassierApp/App.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <thread>
#include <utility>

namespace Lumen {

using namespace Glassier;

namespace {

constexpr Size kLargestBody{1280.0, 720.0};
constexpr Size kSoundBody{480.0, 270.0};   // a sound alone

// The settings window's Player pane: the controls' style, AVKit's or the TV app's. The choice is the player's, read by its window's thread.
struct PlayerPane {
    std::shared_ptr<std::atomic<bool>> tv;
    std::function<void()> changed;
    Runtime::State<int> style = 0;
    Runtime::Element body() {
        using namespace Components;
        const auto choose = [tv = tv, changed = changed, style = style](int index) mutable {
            *tv = index == 1;
            style.Set(index);
            if (changed) changed();
        };
        return GroupedFormView({FormSection(std::nullopt, {FormRow("Controls", SegmentedControl({"AVKit", "TV"}, *tv ? 1 : 0, choose))})});
    }
    bool operator==(const PlayerPane& other) const { return tv == other.tv; }
};

} // namespace

std::filesystem::path FindAssets() {
    std::filesystem::path found = App::FindAssets();
    if (found.empty() && std::filesystem::exists(LUMEN_ASSETS_HINT)) found = LUMEN_ASSETS_HINT;
    return found;
}

std::unique_ptr<Player> Player::Open(const std::filesystem::path& film, const std::filesystem::path& assets, std::string* error) {
    std::future<std::shared_ptr<void>> device = StartWindowDevice();
    std::shared_ptr<Media> media = Media::Open(film, error);
    if (!media) return nullptr;
    std::unique_ptr<Player> player(new Player(std::move(media), film, assets));
    player->device_ = std::move(device);
    return player;
}

Player::Player(std::shared_ptr<Media> media, const std::filesystem::path& film, std::filesystem::path assets)
    : media_(std::move(media)), assets_(std::move(assets)), captions_(media_, assets_), menus_(std::make_shared<Menus>(assets_)), av_(media_, menus_, assets_), tv_(media_, menus_, assets_) {
    stage_->FollowSaved();
    // The chapters' pictures, decoded beside the playing, at twice the list's thumbnail.
    if (!media_->Chapters().empty() && media_->HasVideo())
        tv_.Chapters().SetPictures(std::make_shared<ChapterPictures>(film, static_cast<int>(std::lround(Components::TvChapterThumbnail.width * 2.0)),
                                                                     static_cast<int>(std::lround(Components::TvChapterThumbnail.height * 2.0)), [this] { Redraw(); }));
    // The settings window: System Settings' Appearance pane (the appearance and the Liquid Glass) and the player's own.
    std::vector<App::SidebarPane> panes;
    for (App::SidebarPane& pane : App::SettingsPanes())
        if (pane.builtIn == 0) panes.push_back(std::move(pane));
    App::SidebarPane own;
    own.title = "Player", own.symbol = "play.rectangle";
    own.enclosureLight = {0.0f, 122 / 255.0f, 1.0f, 1.0f}, own.enclosureDark = {10 / 255.0f, 132 / 255.0f, 1.0f, 1.0f};
    own.detail = [this] { return Runtime::Element(PlayerPane{tvStyle_, [this] { Redraw(); }}); };
    panes.push_back(std::move(own));
    settings_ = std::make_unique<App::SettingsWindow>(assets_, stage_, std::move(panes));
}

// The settings window's thread and the pictures' call the player: they end before it does.
Player::~Player() {
    settings_->Close();
    tv_.Chapters().SetPictures(nullptr);
}

Size Player::Body() const {
    if (!media_->HasVideo()) return kSoundBody;
    const Size picture{static_cast<double>(media_->DisplayWidth()), static_cast<double>(media_->DisplayHeight())};
    const double k = std::min({1.0, kLargestBody.width / picture.width, kLargestBody.height / picture.height});
    return {std::round(picture.width * k), std::round(picture.height * k)};
}

App::WindowContent Player::Content() {
    App::WindowContent content;
    content.layers = [this](Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* error) {
        return Draw(renderer, parent, body, scale, appearance, error);
    };
    content.pointer = [this](const Platform::PointerEvent& event) { return Pointer(event); };
    content.key = [this](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) { return Key(key, phase, modifiers); };
    content.moving = [this] { return Controls().Moving() || menus_->Moving(); };
    content.wake = [this] { return Controls().Wake(); };
    content.released = [this] { Release(); };
    return content;
}

// Bottom first: the black around the picture, the picture, the subtitles, the controls, their menu.
bool Player::Draw(Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* error) {
    const double now = Now();
    if (!menus_->Prepare(renderer, error)) return false;
    black_.SetBackgroundColor(0.0f, 0.0f, 0.0f, 1.0f);
    Components::SetLayerFrame(black_, {0.0, 0.0, body.width, body.height});
    // The decoding starts with the window, on its device when the card can decode there.
    media_->Begin(CardDeviceOf(renderer));
    const Size shown = video_.Fit(body, {static_cast<double>(media_->DisplayWidth()), static_cast<double>(media_->DisplayHeight())});
    if (!video_.Show(renderer, media_->Frame(), {shown.width * scale, shown.height * scale}, error)) return false;
    Style& controls = Controls();
    std::vector<Render::Layer*> over;
    if (!controls.Update({renderer, body, scale, appearance, now}, over, error)) return false;
    Render::Layer* const subtitles = captions_.Update(renderer, body, scale, controls.CaptionInset(), error);
    if (subtitles == nullptr) return false;
    std::vector<Render::Layer*> order{&black_, &video_.Root(), subtitles};
    order.insert(order.end(), over.begin(), over.end());
    order.push_back(&menus_->Update(renderer, body, scale, appearance, now));
    Components::ArrangeSublayers(parent, order);
    return true;
}

void Player::Release() {
    menus_->Release(), av_.Release(), tv_.Release(), captions_.Release(), video_.Release();
}

bool Player::Pointer(const Platform::PointerEvent& event) {
    using Type = Platform::PointerEvent::Type;
    const Runtime::PointerPhase phase = phases_.Of(event);
    // An open menu takes every event.
    if (menus_->Pointer(phase, event.position)) return true;
    if (event.button != 0 && (event.type == Type::Down || event.type == Type::Up)) {
        // The secondary button opens the film's menu where it was pressed.
        if (event.type == Type::Down && event.button == 1) OpenMenu(event.position, true);
        return true;
    }
    Controls().Pointer(phase, event.position);
    if (menus_->InWindows()) phases_ = {};
    return true;
}

bool Player::Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    if (menus_->Key(key, phase)) return true;
    const bool down = phase == Runtime::KeyPhase::Down;
    // Tab changes the controls' style; Control and the comma open the settings.
    if (key == Runtime::Key::Tab) {
        if (down) *tvStyle_ = !*tvStyle_;
        return true;
    }
    if (key == Runtime::Key::Comma && modifiers.control) {
        if (down) settings_->Open();
        return true;
    }
    return Controls().Key(key, phase, modifiers);
}

void Player::OpenMenu(Point at, bool pressed) {
    using Components::MenuItem;
    // Lumen's own choice of symbols for its own menu.
    const auto item = [](std::string title, std::string symbol, std::function<void()> action, bool checked = false) {
        MenuItem made;
        made.title = std::move(title), made.action = std::move(action), made.checked = checked, made.symbol = std::move(symbol);
        return made;
    };
    const std::shared_ptr<Media> media = media_;
    Components::MenuRequest request;
    std::vector<MenuItem>& items = request.items;
    items.push_back(item(media->Paused() ? "Play" : "Pause", media->Paused() ? "play.fill" : "pause.fill", [media] { media->SetPaused(!media->Paused()); }));
    if (media->HasSound())
        items.push_back(item(media->Muted() ? "Unmute" : "Mute", media->Muted() ? "speaker.wave.2.fill" : "speaker.slash.fill", [media] { media->SetMuted(!media->Muted()); }));
    MenuItem speed = item("Playback Speed", "speedometer", {});
    for (const double rate : Components::TvDefaultSpeeds())
        speed.submenu.push_back(item(Components::TvSpeedTitle(rate), {}, [media, rate] { media->SetRate(rate); }, media->Rate() == rate));
    items.push_back(std::move(speed));
    if (const std::vector<std::string> names = SoundTrackNames(*media); names.size() > 1) {
        MenuItem audio = item("Audio", "waveform", {});
        for (std::size_t i = 0; i < names.size(); ++i) audio.submenu.push_back(item(names[i], {}, [media, i] { media->SetSoundTrack(i); }, media->HeardSoundTrack() == i));
        items.push_back(std::move(audio));
    }
    if (const Components::SubtitleChoices choices = SubtitleChoicesOf(*media); !choices.tracks.empty()) {
        MenuItem subtitles = item("Subtitles", "captions.bubble", {});
        subtitles.submenu = Components::SubtitleRows(choices, [media](std::optional<std::size_t> track) { media->SetSubtitles(track); });
        items.push_back(std::move(subtitles));
    }
    if (host_ != nullptr) {
        const bool full = host_->IsFullScreen();
        items.push_back(item(full ? "Exit Full Screen" : "Enter Full Screen", full ? "arrow.down.right.and.arrow.up.left" : "arrow.up.left.and.arrow.down.right", [host = host_] { host->ToggleFullScreen(); }));
    }
    items.push_back(MenuItem::Separator());
    MenuItem style = item("Controls", "slider.horizontal.3", {});
    style.submenu.push_back(item("AVKit", {}, [this] { SetTvStyle(false); }, !*tvStyle_));
    style.submenu.push_back(item("TV", {}, [this] { SetTvStyle(true); }, *tvStyle_));
    items.push_back(std::move(style));
    items.push_back(MenuItem::Separator());
    MenuItem settings = item("Settings\xE2\x80\xA6", "gearshape", [this] { settings_->Open(); });
    settings.keyEquivalent = "Ctrl+,";
    items.push_back(std::move(settings));
    request.at = at, request.pressed = pressed;
    menus_->Ask(std::move(request));
}

void Player::SetHost(Platform::WindowHost* host) {
    const std::lock_guard<std::mutex> lock(hostMutex_);
    host_ = host;
    menus_->SetHost(host), av_.SetHost(host), tv_.SetHost(host);
}

void Player::Redraw() {
    const std::lock_guard<std::mutex> lock(hostMutex_);
    if (host_ != nullptr) host_->RequestFrame();
}

void Player::Pace(const std::atomic<bool>& stop) {
    constexpr double kLook = 0.02;   // how often a paused or starved film is looked at again
    while (!stop) {
        const std::optional<double> due = media_->UntilNextPicture();
        Rest(std::min(due.value_or(kLook), kLook));
        if (!due || *due > kLook) continue;
        Redraw();
        // The frame takes the picture; until it has, the same one would be due again at once.
        Rest(0.002);
    }
}

int Player::Run(App::WindowOptions options, App::WindowContent content, std::string* error) {
    options.program = "Lumen";
    options.body = Body();
    options.pictureContent = true;
    options.stage = stage_, options.backdrop = false;
    options.hosted = [this](Platform::WindowHost* host) { SetHost(host); };
    for (Style* const style : {static_cast<Style*>(&av_), static_cast<Style*>(&tv_)}) style->SetTitleBar(Window::TitleBarHeightOf(options.toolbar));
    std::atomic<bool> stop{false};
    std::thread pacer([&] { Pace(stop); });
    const int code = App::RunWindow(assets_, options, std::move(content), error);
    stop = true;
    pacer.join();
    settings_->Close();
    return code;
}

} // namespace Lumen

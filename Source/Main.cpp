// A film in a Glassier window: Lumen <file>, under the player controls (Controls.h). --dark and --light choose the appearance for this run,
// --no-activate leaves the focus where it is, --timing prints the frame stages' times at the end, --controls holds the controls shown, --context opens the film's menu, --glass <0..1> sets how much the glass is tinted, --audio opens the TV style's audio menu, --scrub holds the TV style's timeline as a scrub does, --speeds opens the speed menu, --subtitles <track, on or off> chooses the subtitles, --subtitle-menu opens their menu, --subtitle-style <0 to 3> draws them with one of the caption styles for this run, --chapters opens the TV style's chapters popover (--chapter-scroll <lines> scrolls its list, --chapter-hover <row> shows a row as under the pointer), --settings <pane> opens the settings window at a pane, --rate <n> starts at a speed, --style tv starts with the TV app's controls (Tab changes between the two), --volume <0 to 1> and --mute set the sound, --capture <png> writes the
// window's picture as it was after a hundred frames (a check that needs no screenshot).
#include "Captions.h"
#include "CommandLine.h"
#include "Controls.h"
#include "TvControls.h"
#include "Media/Card.h"
#include "Media/ChapterPictures.h"
#include "Media/Media.h"
#include "Pace.h"
#include "Video/VideoLayer.h"

#include <Glassier/Components/GlassPreference.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Material/Recipe/GlassRecipe.h>
#include <Glassier/Platform/ImageIo.h>
#include <Glassier/Runtime/Timing.h>
#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/SegmentedControl.h>
#include <Glassier/UI.h>
#include <GlassierApp/App.h>
#include <GlassierApp/SettingsWindow.h>
#include <GlassierApp/Stage.h>
#include <GlassierApp/Window.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <future>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace Glassier;

// The window opens at the picture's size, no larger than this body (the size of a sound alone too).
constexpr Size kLargestBody{1280.0, 720.0};
constexpr Size kSoundBody{480.0, 270.0};

Size BodyFor(const Lumen::Media& media) {
    if (!media.HasVideo()) return kSoundBody;
    const Size picture{static_cast<double>(media.DisplayWidth()), static_cast<double>(media.DisplayHeight())};
    const double k = std::min({1.0, kLargestBody.width / picture.width, kLargestBody.height / picture.height});
    return {std::round(picture.width * k), std::round(picture.height * k)};
}

// The settings window's Player pane: the controls' style, AVKit's or the TV app's. The choice is the window's, read by its thread.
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

int Run(int argc, char** argv) {
    const App::Arguments arguments(argc, argv);
    const auto file = Lumen::FileArgument(argc, argv);
    if (!file) {
        App::ReportFailure("Lumen", "No file was given: start the program with a film's path, or drop the file on the program.");
        return 2;
    }
    std::filesystem::path resources = App::FindAssets();
    if (resources.empty() && std::filesystem::exists(LUMEN_ASSETS_HINT)) resources = LUMEN_ASSETS_HINT;
    if (resources.empty()) {
        App::ReportFailure("Lumen", "Glassier's Assets were not found above the program, nor named by GLASSIER_ASSETS.");
        return 2;
    }
    Timing::SetEnabled(arguments.Has("--timing"));
    std::string error;
    // The windows' device is made while the film is opened.
    const std::future<std::shared_ptr<void>> device = Lumen::StartWindowDevice();
    const std::shared_ptr<Lumen::Media> media = Lumen::Media::Open(*file, &error);
    if (!media) {
        App::ReportFailure("Lumen", error);
        return 1;
    }
    if (!media->AudioFailure().empty()) std::fprintf(stderr, "Lumen: the film plays silent: %s\n", media->AudioFailure().c_str());
    const auto video = std::make_shared<Lumen::VideoLayer>();
    const auto black = std::make_shared<Render::Layer>();
    const auto captions = std::make_shared<Lumen::Captions>(media, resources);
    // The two styles of controls over the one film: AVKit's and the TV app's; --style tv starts with the second, Tab changes.
    struct Styles {
        Lumen::Controls av;
        Lumen::TvControls tv;
        std::shared_ptr<std::atomic<bool>> tvStyle;   // the settings window's thread writes it too
        std::shared_ptr<Lumen::Media> media = {};
        std::function<void()> openSettings = {};
        std::span<Render::Layer* const> Update(Platform::WindowRenderer& renderer, Size body, double scale, Appearance appearance, std::string* why) {
            return *tvStyle ? tv.Update(renderer, body, scale, appearance, why) : av.Update(renderer, body, scale, appearance, why);
        }
        bool Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
            if (key == Runtime::Key::Tab) {
                if (phase == Runtime::KeyPhase::Down) *tvStyle = !*tvStyle;
                return true;
            }
            // Control and the comma: the settings window.
            if (key == Runtime::Key::Comma && modifiers.control) {
                if (phase == Runtime::KeyPhase::Down && openSettings) openSettings();
                return true;
            }
            return *tvStyle ? tv.Key(key, phase, modifiers) : av.Key(key, phase, modifiers);
        }
        bool Pointer(const Platform::PointerEvent& event) {
            // The secondary button opens the film's menu where it was pressed, unless a menu is already open there.
            if (event.type == Platform::PointerEvent::Type::Down && event.button == 1) {
                Context(event.position, true);
                return true;
            }
            return *tvStyle ? tv.Pointer(event) : av.Pointer(event);
        }
        // The film's menu: what the controls do, then the controls' style.
        void Context(Point at, bool pressed) {
            using Components::MenuItem;
            // Lumen's own choice of symbols for its own menu.
            const auto item = [](std::string title, std::function<void()> action, bool checked = false, std::string symbol = {}) {
                MenuItem made;
                made.title = std::move(title), made.action = std::move(action), made.checked = checked, made.symbol = std::move(symbol);
                return made;
            };
            Components::MenuRequest request;
            request.items.push_back(item(media->Paused() ? "Play" : "Pause", [media = media] { media->SetPaused(!media->Paused()); }, false, media->Paused() ? "play.fill" : "pause.fill"));
            if (media->HasSound()) request.items.push_back(item(media->Muted() ? "Unmute" : "Mute", [media = media] { media->SetMuted(!media->Muted()); }, false, media->Muted() ? "speaker.wave.2.fill" : "speaker.slash.fill"));
            MenuItem speed = item("Playback Speed", {}, false, "speedometer");
            for (const double rate : Components::TvDefaultSpeeds())
                speed.submenu.push_back(item(Components::TvSpeedTitle(rate), [media = media, rate] { media->SetRate(rate); }, media->Rate() == rate));
            request.items.push_back(std::move(speed));
            if (const std::vector<Lumen::SoundTrack> tracks = media->SoundTracks(); tracks.size() > 1) {
                MenuItem audio = item("Audio", {}, false, "waveform");
                const std::vector<std::string> names = Lumen::SoundTrackNames(*media);
                for (std::size_t i = 0; i < names.size(); ++i) audio.submenu.push_back(item(names[i], [media = media, i] { media->SetSoundTrack(i); }, media->HeardSoundTrack() == i));
                request.items.push_back(std::move(audio));
            }
            if (Components::SubtitleChoices choices = Lumen::SubtitleChoicesOf(*media); !choices.tracks.empty()) {
                MenuItem subtitles = item("Subtitles", {}, false, "captions.bubble");
                subtitles.submenu = Components::SubtitleRows(choices, [media = media](std::optional<std::size_t> track) { media->SetSubtitles(track); });
                request.items.push_back(std::move(subtitles));
            }
            if (host != nullptr) request.items.push_back(item(host->IsFullScreen() ? "Exit Full Screen" : "Enter Full Screen", [host = host] { host->ToggleFullScreen(); }, false,
                                             host->IsFullScreen() ? "arrow.down.right.and.arrow.up.left" : "arrow.up.left.and.arrow.down.right"));
            request.items.push_back(MenuItem::Separator());
            MenuItem style = item("Controls", {}, false, "slider.horizontal.3");
            style.submenu.push_back(item("AVKit", [this] { *tvStyle = false; }, !*tvStyle));
            style.submenu.push_back(item("TV", [this] { *tvStyle = true; }, *tvStyle));
            request.items.push_back(std::move(style));
            if (openSettings) {
                MenuItem settings = item("Settings\xE2\x80\xA6", openSettings, false, "gearshape");
                settings.keyEquivalent = "Ctrl+,";
                request.items.push_back(MenuItem::Separator());
                request.items.push_back(std::move(settings));
            }
            request.at = at, request.pressed = pressed;
            if (*tvStyle) tv.Ask(std::move(request));
            else av.Ask(std::move(request));
        }
        void SetTint(float amount) {
            tint = amount;
            // Past 1 it is the increased case (the one Reduce Transparency shares).
            Material::Recipe::SetSystemGlassDiffusion(amount > 1.0f ? Material::Recipe::GlassDiffusionValue{1.0f, true} : Material::Recipe::GlassDiffusionValue{amount, false});
        }
        Platform::WindowHost* host = nullptr;
        float tint = Components::GlassTintAmountDefault;
        bool Moving() const { return *tvStyle ? tv.Moving() : av.Moving(); }
        std::optional<double> Wake() const { return *tvStyle ? tv.Wake() : av.Wake(); }
        void Release() { av.Release(), tv.Release(); }
        void Hold() { av.Hold(), tv.Hold(); }
        // AVKit does not move the captions for its controls (legibleContentInsets is its client's, zero unless set); the TV app does.
        double CaptionInset() const { return *tvStyle ? tv.CaptionInset() : 0.0; }
        void AskSubtitles() { av.AskSubtitles(), tv.AskSubtitles(); }
        void AskSpeeds() { av.AskSpeeds(), tv.AskSpeeds(); }
        void AskTracks() { tv.AskTracks(); }
        void AskChapters() { tv.AskChapters(); }
        void PopupFlags() { av.PopupFlags(), tv.PopupFlags(); }
        void SetHost(Platform::WindowHost* window) { host = window, av.SetHost(window), tv.SetHost(window); }
        void SetTitleBar(double height) { av.SetTitleBar(height), tv.SetTitleBar(height); }
    };
    const auto controls = std::make_shared<Styles>(Styles{Lumen::Controls(media, resources), Lumen::TvControls(media, resources), std::make_shared<std::atomic<bool>>(false), media});
    if (const auto tint = arguments.Value("--glass")) controls->SetTint(static_cast<float>(std::atof(tint->c_str())));
    if (const auto style = arguments.Value("--style")) *controls->tvStyle = *style == "tv";
    if (arguments.Has("--controls")) controls->Hold();
    if (arguments.Has("--speeds")) controls->Hold(), controls->AskSpeeds();
    if (arguments.Has("--subtitle-menu")) controls->Hold(), controls->AskSubtitles();
    if (arguments.Has("--scrub")) controls->tv.HoldScrub();
    if (arguments.Has("--popups")) controls->PopupFlags();
    if (arguments.Has("--adaptive")) controls->av.SetAdaptive(true);
    if (arguments.Has("--audio")) controls->Hold(), controls->AskTracks();
    if (arguments.Has("--chapters")) controls->Hold(), controls->AskChapters();
    if (const auto rate = arguments.Value("--rate")) media->SetRate(std::atof(rate->c_str()));
    if (const auto volume = arguments.Value("--volume")) media->SetVolume(std::atof(volume->c_str()));
    if (arguments.Has("--mute")) media->SetMuted(true);
    if (const auto track = arguments.Value("--track")) media->SetSoundTrack(static_cast<std::size_t>(std::atoi(track->c_str())));
    if (const auto subtitles = arguments.Value("--subtitles"))
        media->SetSubtitles(*subtitles == "off" ? std::nullopt : *subtitles == "on" ? media->SubtitlesToShow() : std::optional<std::size_t>(static_cast<std::size_t>(std::max(std::atoi(subtitles->c_str()), 0))));
    if (const auto look = arguments.Value("--subtitle-style")) Lumen::ShowCaptionStyle(static_cast<Lumen::CaptionStyle>(std::clamp(std::atoi(look->c_str()), 0, 3)));
    if (arguments.Has("--tracks")) {
        for (const Lumen::SoundTrack& track : media->SoundTracks()) std::fprintf(stderr, "track: '%s' '%s'\n", track.title.c_str(), track.language.c_str());
        const Components::SubtitleChoices choices = Lumen::SubtitleChoicesOf(*media);
        for (std::size_t i = 0; i < choices.tracks.size(); ++i) std::fprintf(stderr, "subtitles: '%s'%s\n", choices.tracks[i].c_str(), choices.shown == i ? ", shown" : "");
    }
    std::fflush(stderr);
    const double began = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    App::WindowContent content;
    const auto capture = arguments.Value("--capture");
    const auto frames = std::make_shared<int>(0);
    content.layers = [media, video, captions, black, controls, capture, frames, arguments](Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* why) {
        if (!capture && arguments.Has("--tracks") && ++*frames == 200)
            std::fprintf(stderr, "heard track %zu at %.2f s\n", media->HeardSoundTrack(), media->Position()), std::fflush(stderr);
        if (capture && ++*frames == 100) {
            Image drawn;
            std::string failure;
            if (!renderer.ReadBack(drawn, &failure) || !SavePng(drawn, std::filesystem::path(*capture).wstring()))
                std::fprintf(stderr, "Lumen: the capture was not written: %s\n", failure.c_str());
            // With a menu in its own window, that window's picture beside the capture.
            if (controls->host != nullptr)
                if (Platform::WindowRenderer* const popup = controls->host->PopupRenderer(0, &failure)) {
                    Image menu;
                    if (popup->ReadBack(menu, &failure)) SavePng(menu, (std::filesystem::path(*capture).replace_extension(".popup.png")).wstring());
                }
        }
        black->SetBackgroundColor(0.0f, 0.0f, 0.0f, 1.0f);
        Components::SetLayerFrame(*black, {0.0, 0.0, body.width, body.height});
        // The decoding starts with the window, on its device when the card can decode there.
        media->Begin(Lumen::CardDeviceOf(renderer));
        const Size shown = video->Fit(body, {static_cast<double>(media->DisplayWidth()), static_cast<double>(media->DisplayHeight())});
        if (!video->Show(renderer, media->Frame(), {shown.width * scale, shown.height * scale}, why)) return false;
        const std::span<Render::Layer* const> over = controls->Update(renderer, body, scale, appearance, why);
        if (over.empty()) return false;
        Render::Layer* const subtitles = captions->Update(renderer, body, scale, controls->CaptionInset(), why);
        if (subtitles == nullptr) return false;
        std::vector<Render::Layer*> order{black.get(), &video->Root(), subtitles};
        order.insert(order.end(), over.begin(), over.end());
        Components::ArrangeSublayers(parent, order);
        return true;
    };
    content.key = [controls](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) { return controls->Key(key, phase, modifiers); };
    content.pointer = [controls](const Platform::PointerEvent& event) { return controls->Pointer(event); };
    content.moving = [controls] { return controls->Moving(); };
    content.wake = [controls] { return controls->Wake(); };
    content.released = [video, captions, controls] { controls->Release(), captions->Release(), video->Release(); };

    App::WindowOptions options;
    options.body = BodyFor(*media);
    options.pictureContent = true;
    options.activates = !arguments.Has("--no-activate");
    options.drawsCovered = capture.has_value();
    // The appearance is the stage's: the saved one, the settings window's choice, or the flag's for this run.
    const auto stage = std::make_shared<App::Stage>();
    stage->FollowSaved();
    if (arguments.Has("--dark") || arguments.Has("--light")) {
        App::StageChoices run = stage->Choices();
        run.appearance = arguments.Has("--dark") ? App::AppearanceChoice::Dark : App::AppearanceChoice::Light;
        stage->Set(run);
    }
    options.stage = stage, options.backdrop = false;
    // The window draws when a picture is due, not at every refresh of the display: a thread rests until the next picture's time and
    // asks for one frame then.
    struct Pacing {
        std::mutex mutex;
        Platform::WindowHost* host = nullptr;
        std::atomic<bool> stop{false};
    };
    const auto pacing = std::make_shared<Pacing>();
    // The settings window: System Settings' Appearance pane (the appearance and the Liquid Glass) and the player's own.
    const auto redraw = [pacing] {
        std::lock_guard<std::mutex> lock(pacing->mutex);
        if (pacing->host != nullptr) pacing->host->RequestFrame();
    };
    // The chapters' pictures, decoded beside the playing, at twice the list's thumbnail.
    if (!media->Chapters().empty() && media->HasVideo())
        controls->tv.SetChapterPictures(std::make_shared<Lumen::ChapterPictures>(
            *file, static_cast<int>(std::lround(Components::TvChapterThumbnail.width * 2.0)), static_cast<int>(std::lround(Components::TvChapterThumbnail.height * 2.0)), redraw));
    if (const auto lines = arguments.Value("--chapter-scroll")) controls->tv.ScrollChapters(std::atof(lines->c_str()));
    if (const auto row = arguments.Value("--chapter-hover")) controls->tv.HoverChapter(std::atoi(row->c_str()));
    std::vector<App::SidebarPane> panes;
    for (App::SidebarPane& pane : App::SettingsPanes())
        if (pane.builtIn == 0) panes.push_back(std::move(pane));
    App::SidebarPane player;
    player.title = "Player", player.symbol = "play.rectangle";
    player.enclosureLight = {0.0f, 122 / 255.0f, 1.0f, 1.0f}, player.enclosureDark = {10 / 255.0f, 132 / 255.0f, 1.0f, 1.0f};
    player.detail = [style = controls->tvStyle, redraw] { return Runtime::Element(PlayerPane{style, redraw}); };
    panes.push_back(std::move(player));
    const auto settings = std::make_shared<App::SettingsWindow>(resources, stage, std::move(panes));
    controls->openSettings = [settings] { settings->Open(); };
    if (const auto pane = arguments.Value("--settings")) {
        if (capture) settings->Capture(std::filesystem::path(*capture).replace_extension(".settings.png"));
        settings->Open(false, *pane);
    }
    if (arguments.Has("--context")) controls->Hold(), controls->Context({420.0, 180.0}, false);
    controls->SetTitleBar(Window::TitleBarHeightOf(options.toolbar));
    options.hosted = [pacing, controls](Platform::WindowHost* host) {
        controls->SetHost(host);
        std::lock_guard<std::mutex> lock(pacing->mutex);
        pacing->host = host;
    };
    std::thread pacer([pacing, media] {
        constexpr double kLook = 0.02;   // how often a paused or starved film is looked at again
        while (!pacing->stop) {
            const std::optional<double> due = media->UntilNextPicture();
            if (!due) {
                Lumen::Rest(kLook);
                continue;
            }
            Lumen::Rest(std::min(*due, kLook));
            if (*due > kLook) continue;
            {
                std::lock_guard<std::mutex> lock(pacing->mutex);
                if (pacing->host != nullptr) pacing->host->RequestFrame();
            }
            // The frame takes the picture; until it has, the same one would be due again at once.
            Lumen::Rest(0.002);
        }
    });
    const int code = App::RunWindow(resources, options, std::move(content), &error);
    pacing->stop = true;
    pacer.join();
    controls->openSettings = {};
    settings->Close();
    if (code != 0) App::ReportFailure("Lumen", error);
    if (arguments.Has("--timing")) {
        const double lasted = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() - began;
        std::fprintf(stderr, "Lumen: the film was at %.2f s after %.2f s, at a speed of %g\n", media->Position(), lasted, media->Rate());
        Timing::PrintTable(stderr);
    }
    return code;
}

} // namespace

int main(int argc, char** argv) { return Run(argc, argv); }

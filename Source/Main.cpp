// A film in a Glassier window: Lumen <file>, under the player controls (Controls.h). --dark and --light choose the appearance for this run,
// --no-activate leaves the focus where it is, --timing prints the frame stages' times at the end, --controls holds the controls shown, --audio opens the TV style's audio menu, --scrub holds the TV style's timeline as a scrub does, --speeds opens the speed menu, --rate <n> starts at a speed, --style tv starts with the TV app's controls (Tab changes between the two), --volume <0 to 1> and --mute set the sound, --capture <png> writes the
// window's picture as it was after a hundred frames (a check that needs no screenshot).
#include "CommandLine.h"
#include "Controls.h"
#include "TvControls.h"
#include "Media/Media.h"
#include "Pace.h"
#include "Video/VideoLayer.h"

#include <Glassier/Components/LayerParts.h>
#include <Glassier/Platform/ImageIo.h>
#include <Glassier/Runtime/Timing.h>
#include <GlassierApp/App.h>
#include <GlassierApp/Window.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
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
    std::string error;
    const std::shared_ptr<Lumen::Media> media = Lumen::Media::Open(*file, &error);
    if (!media) {
        App::ReportFailure("Lumen", error);
        return 1;
    }
    if (!media->AudioFailure().empty()) std::fprintf(stderr, "Lumen: the film plays silent: %s\n", media->AudioFailure().c_str());
    Timing::SetEnabled(arguments.Has("--timing"));

    const auto video = std::make_shared<Lumen::VideoLayer>();
    const auto black = std::make_shared<Render::Layer>();
    // The two styles of controls over the one film: AVKit's and the TV app's; --style tv starts with the second, Tab changes.
    struct Styles {
        Lumen::Controls av;
        Lumen::TvControls tv;
        bool useTv = false;
        std::span<Render::Layer* const> Update(Platform::WindowRenderer& renderer, Size body, double scale, Appearance appearance, std::string* why) {
            return useTv ? tv.Update(renderer, body, scale, appearance, why) : av.Update(renderer, body, scale, appearance, why);
        }
        bool Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
            if (key == Runtime::Key::Tab) {
                if (phase == Runtime::KeyPhase::Down) useTv = !useTv;
                return true;
            }
            return useTv ? tv.Key(key, phase, modifiers) : av.Key(key, phase, modifiers);
        }
        bool Pointer(const Platform::PointerEvent& event) { return useTv ? tv.Pointer(event) : av.Pointer(event); }
        bool Moving() const { return useTv ? tv.Moving() : av.Moving(); }
        std::optional<double> Wake() const { return useTv ? tv.Wake() : av.Wake(); }
        void Release() { av.Release(), tv.Release(); }
        void Hold() { av.Hold(), tv.Hold(); }
        void AskSpeeds() { av.AskSpeeds(), tv.AskSpeeds(); }
        void AskTracks() { tv.AskTracks(); }
        void SetHost(Platform::WindowHost* host) { av.SetHost(host), tv.SetHost(host); }
        void SetTitleBar(double height) { av.SetTitleBar(height), tv.SetTitleBar(height); }
    };
    const auto controls = std::make_shared<Styles>(Styles{Lumen::Controls(media, resources), Lumen::TvControls(media, resources)});
    if (const auto style = arguments.Value("--style")) controls->useTv = *style == "tv";
    if (arguments.Has("--controls")) controls->Hold();
    if (arguments.Has("--speeds")) controls->Hold(), controls->AskSpeeds();
    if (arguments.Has("--scrub")) controls->tv.HoldScrub();
    if (arguments.Has("--audio")) controls->Hold(), controls->AskTracks();
    if (const auto rate = arguments.Value("--rate")) media->SetRate(std::atof(rate->c_str()));
    if (const auto volume = arguments.Value("--volume")) media->SetVolume(std::atof(volume->c_str()));
    if (arguments.Has("--mute")) media->SetMuted(true);
    if (const auto track = arguments.Value("--track")) media->SetSoundTrack(static_cast<std::size_t>(std::atoi(track->c_str())));
    if (arguments.Has("--tracks"))
        for (const Lumen::SoundTrack& track : media->SoundTracks()) std::fprintf(stderr, "track: '%s' '%s'\n", track.title.c_str(), track.language.c_str());
    std::fflush(stderr);
    const double began = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    App::WindowContent content;
    const auto capture = arguments.Value("--capture");
    const auto frames = std::make_shared<int>(0);
    content.layers = [media, video, black, controls, capture, frames, arguments](Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* why) {
        if (!capture && arguments.Has("--tracks") && ++*frames == 200)
            std::fprintf(stderr, "heard track %zu at %.2f s\n", media->HeardSoundTrack(), media->Position()), std::fflush(stderr);
        if (capture && ++*frames == 100) {
            Image drawn;
            std::string failure;
            if (!renderer.ReadBack(drawn, &failure) || !SavePng(drawn, std::filesystem::path(*capture).wstring()))
                std::fprintf(stderr, "Lumen: the capture was not written: %s\n", failure.c_str());
        }
        black->SetBackgroundColor(0.0f, 0.0f, 0.0f, 1.0f);
        Components::SetLayerFrame(*black, {0.0, 0.0, body.width, body.height});
        // The decoding starts with the window, on its device when the card can decode there.
        media->Begin(Lumen::CardDeviceOf(renderer));
        const Size shown = video->Fit(body, {static_cast<double>(media->DisplayWidth()), static_cast<double>(media->DisplayHeight())});
        if (!video->Show(renderer, media->Frame(), {shown.width * scale, shown.height * scale}, why)) return false;
        const std::span<Render::Layer* const> over = controls->Update(renderer, body, scale, appearance, why);
        if (over.empty()) return false;
        std::vector<Render::Layer*> order{black.get(), &video->Root()};
        order.insert(order.end(), over.begin(), over.end());
        Components::ArrangeSublayers(parent, order);
        return true;
    };
    content.key = [controls](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) { return controls->Key(key, phase, modifiers); };
    content.pointer = [controls](const Platform::PointerEvent& event) { return controls->Pointer(event); };
    content.moving = [controls] { return controls->Moving(); };
    content.wake = [controls] { return controls->Wake(); };
    content.released = [video, controls] { controls->Release(), video->Release(); };

    App::WindowOptions options;
    options.body = BodyFor(*media);
    options.pictureContent = true;
    options.activates = !arguments.Has("--no-activate");
    if (arguments.Has("--dark") || arguments.Has("--light")) options.theme = arguments.Theme();
    // The window draws when a picture is due, not at every refresh of the display: a thread rests until the next picture's time and
    // asks for one frame then.
    struct Pacing {
        std::mutex mutex;
        Platform::WindowHost* host = nullptr;
        std::atomic<bool> stop{false};
    };
    const auto pacing = std::make_shared<Pacing>();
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

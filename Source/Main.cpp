// A film in a Glassier window: Player <file>, under the player controls (Controls.h). --dark and --light choose the appearance for this run,
// --no-activate leaves the focus where it is, --timing prints the frame stages' times at the end, --controls holds the controls shown, --capture <png> writes the
// window's picture as it was after a hundred frames (a check that needs no screenshot).
#include "CommandLine.h"
#include "Controls.h"
#include "Media/Media.h"
#include "Pace.h"
#include "Video/VideoLayer.h"

#include <Glassier/Components/LayerParts.h>
#include <Glassier/Platform/ImageIo.h>
#include <Glassier/Runtime/Timing.h>
#include <GlassierApp/App.h>
#include <GlassierApp/Window.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace {

using namespace Glassier;

// The window opens at the picture's size, no larger than this body (the size of a sound alone too).
constexpr Size kLargestBody{1280.0, 720.0};
constexpr Size kSoundBody{480.0, 270.0};

Size BodyFor(const Player::Media& media) {
    if (!media.HasVideo()) return kSoundBody;
    const Size picture{static_cast<double>(media.DisplayWidth()), static_cast<double>(media.DisplayHeight())};
    const double k = std::min({1.0, kLargestBody.width / picture.width, kLargestBody.height / picture.height});
    return {std::round(picture.width * k), std::round(picture.height * k)};
}

int Run(int argc, char** argv) {
    const App::Arguments arguments(argc, argv);
    const auto file = Player::FileArgument(argc, argv);
    if (!file) {
        App::ReportFailure("Player", "No file was given: start the program with a film's path, or drop the file on the program.");
        return 2;
    }
    std::filesystem::path resources = App::FindAssets();
    if (resources.empty() && std::filesystem::exists(PLAYER_ASSETS_HINT)) resources = PLAYER_ASSETS_HINT;
    if (resources.empty()) {
        App::ReportFailure("Player", "Glassier's Assets were not found above the program, nor named by GLASSIER_ASSETS.");
        return 2;
    }
    std::string error;
    const std::shared_ptr<Player::Media> media = Player::Media::Open(*file, &error);
    if (!media) {
        App::ReportFailure("Player", error);
        return 1;
    }
    if (!media->AudioFailure().empty()) std::fprintf(stderr, "Player: the film plays silent: %s\n", media->AudioFailure().c_str());
    Timing::SetEnabled(arguments.Has("--timing"));

    const auto video = std::make_shared<Player::VideoLayer>();
    const auto black = std::make_shared<Render::Layer>();
    const auto controls = std::make_shared<Player::Controls>(media, resources);
    if (arguments.Has("--controls")) controls->Hold();
    App::WindowContent content;
    const auto capture = arguments.Value("--capture");
    const auto frames = std::make_shared<int>(0);
    content.layers = [media, video, black, controls, capture, frames](Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance, std::string* why) {
        if (capture && ++*frames == 100) {
            Image drawn;
            std::string failure;
            if (!renderer.ReadBack(drawn, &failure) || !SavePng(drawn, std::filesystem::path(*capture).wstring()))
                std::fprintf(stderr, "Player: the capture was not written: %s\n", failure.c_str());
        }
        black->SetBackgroundColor(0.0f, 0.0f, 0.0f, 1.0f);
        Components::SetLayerFrame(*black, {0.0, 0.0, body.width, body.height});
        // The decoding starts with the window, on its device when the card can decode there.
        media->Begin(Player::CardDeviceOf(renderer));
        const Size shown = video->Fit(body, {static_cast<double>(media->DisplayWidth()), static_cast<double>(media->DisplayHeight())});
        if (!video->Show(renderer, media->Frame(), {shown.width * scale, shown.height * scale}, why)) return false;
        Render::Layer* const over = controls->Update(renderer, body, scale, why);
        if (over == nullptr) return false;
        Render::Layer* const order[] = {black.get(), &video->Root(), over};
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
    options.hosted = [pacing](Platform::WindowHost* host) {
        std::lock_guard<std::mutex> lock(pacing->mutex);
        pacing->host = host;
    };
    std::thread pacer([pacing, media] {
        constexpr double kLook = 0.02;   // how often a paused or starved film is looked at again
        while (!pacing->stop) {
            const std::optional<double> due = media->UntilNextPicture();
            if (!due) {
                Player::Rest(kLook);
                continue;
            }
            Player::Rest(std::min(*due, kLook));
            if (*due > kLook) continue;
            {
                std::lock_guard<std::mutex> lock(pacing->mutex);
                if (pacing->host != nullptr) pacing->host->RequestFrame();
            }
            // The frame takes the picture; until it has, the same one would be due again at once.
            Player::Rest(0.002);
        }
    });
    const int code = App::RunWindow(resources, options, std::move(content), &error);
    pacing->stop = true;
    pacer.join();
    if (code != 0) App::ReportFailure("Player", error);
    if (arguments.Has("--timing")) Timing::PrintTable(stderr);
    return code;
}

} // namespace

int main(int argc, char** argv) { return Run(argc, argv); }

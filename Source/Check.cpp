// The player looked at without being the user's: LumenCheck <film>.
//   --dump <png>: its content drawn with no window (GlassierApp/Dump.h: --do, --scale, --settle, --timing). Menus are over the controls there and the
//       chapters' popover, a window, does not open.
//       --framed gives it the window it would be in: its traffic lights, corners, rim and shadow, on nothing, as macOS pictures a window alone. --lights dark
//       gives it the traffic lights of the dark appearance, which over a film are the light ones.
//   Else in its window, which leaves the focus where it is. --capture <png> writes its picture after a hundred frames (--after <n>), with <png>.popup.png
//       of a menu or popover in a window of its own and <png>.settings.png of the settings window; --popups gives every menu its window;
//       --timing prints the frames' times and the film's at the end.
//   --address <url> plays what is there, as a film of an add-on's, in place of a file; with --torrents <folder>, a magnet link too, from those
//       who share it on this machine (x.pe=), kept in the folder.
// Either: --style tv, --dark, --light, --controls holds the controls shown, --scrub holds the TV style's timeline as a scrub does, --speeds,
//   --subtitle-menu, --audio, --chapters (--chapter-scroll <lines>, --chapter-hover <row>) and --context open a menu, --settings <pane> the
//   settings window, --glass <0 to 1> tints them; --paused, --at <seconds>, --rate <n>,
//   --volume <0 to 1>, --mute, --track <n>, --subtitles <track, on or off>, --subtitle-style <0 to 3> and --tracks (prints them) are the film's.
//   --remember reads and writes the films played (GLASSIER_PREFERENCES names a folder that is not the person's), --then <film> changes to it.
//   --start stage|shelf|light: no film, the start screen (it writes that choice); --start library: the catalogue; --leave puts the film away for it.
//   --drag <file> holds a file over the window, --drop <file> lets it go there.
//   --add-ons-pane draws that pane in place of the player, for --dump.
//   --add-on <address> asks an add-on who it is, as the Add-ons pane does (--settings Add-ons shows it); it is not kept.
//   --state prints how the film is at the end.
#include "CommandLine.h"
#include "Photon/AddOnsPane.h"
#include "Photon/Torrents.h"
#include "Player.h"

#include <Glassier/Material/Recipe/GlassRecipe.h>
#include <Glassier/Platform/ImageIo.h>
#include <Glassier/Runtime/Timing.h>
#include <GlassierApp/App.h>
#include <GlassierApp/Dump.h>
#include <GlassierApp/TrafficLightsDriver.h>
#include <GlassierApp/WindowFrame.h>

#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Window/Frame.h>
#include <Glassier/Window/WindowLayers.h>
#include <GlassierApp/ViewWindow.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

namespace {

using namespace Glassier;

double Seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

double Number(const std::string& text) { return std::atof(text.c_str()); }

void PrepareFilm(const App::Arguments& arguments, Lumen::Media& film) {
    if (const auto rate = arguments.Value("--rate")) film.SetRate(Number(*rate));
    if (const auto volume = arguments.Value("--volume")) film.SetVolume(Number(*volume));
    if (arguments.Has("--mute")) film.SetMuted(true);
    if (const auto track = arguments.Value("--track")) film.SetSoundTrack(static_cast<std::size_t>(std::atoi(track->c_str())));
    if (const auto shown = arguments.Value("--subtitles")) {
        if (*shown == "off") film.SetSubtitles(std::nullopt);
        else film.SetSubtitles(*shown == "on" ? film.SubtitlesToShow() : std::optional<std::size_t>(static_cast<std::size_t>(std::max(std::atoi(shown->c_str()), 0))));
    }
    if (const auto look = arguments.Value("--subtitle-style")) Lumen::ShowCaptionStyle(static_cast<Lumen::CaptionStyle>(std::clamp(std::atoi(look->c_str()), 0, 3)));
    if (const auto at = arguments.Value("--at")) film.Seek(Number(*at));
    if (arguments.Has("--paused")) film.SetPaused(true);
    if (!arguments.Has("--tracks")) return;
    for (const Lumen::SoundTrack& track : film.SoundTracks()) std::fprintf(stderr, "track: '%s' '%s'\n", track.title.c_str(), track.language.c_str());
    const Components::SubtitleChoices choices = Lumen::SubtitleChoicesOf(film);
    for (std::size_t i = 0; i < choices.tracks.size(); ++i) std::fprintf(stderr, "subtitles: '%s'%s\n", choices.tracks[i].c_str(), choices.shown == i ? ", shown" : "");
}

void PrintState(const Lumen::Media& film) {
    const std::optional<std::size_t> subtitles = Lumen::SubtitleChoicesOf(film).shown;
    std::fprintf(stderr, "state: %.2f s, %s, rate %g, volume %.3f%s, track %zu, subtitles %s\n", film.Position(), film.Paused() ? "paused" : "playing", film.Rate(), film.Volume(),
                 film.Muted() ? " muted" : "", film.HeardSoundTrack(), subtitles ? std::to_string(*subtitles).c_str() : "off");
}

void PreparePlayer(const App::Arguments& arguments, Lumen::Player& player) {
    if (arguments.Has("--dark") || arguments.Has("--light")) {
        App::StageChoices run = player.Theme().Choices();
        run.appearance = arguments.Has("--dark") ? App::AppearanceChoice::Dark : App::AppearanceChoice::Light;
        player.Theme().Set(run);
    }
    // Past 1 it is the increased case (the one Reduce Transparency shares).
    if (const auto tint = arguments.Value("--glass")) {
        const float amount = static_cast<float>(Number(*tint));
        Material::Recipe::SetSystemGlassDiffusion({std::min(amount, 1.0f), amount > 1.0f});
    }
    player.SetTvStyle(arguments.Value("--style").value_or("") == "tv");
    if (arguments.Has("--popups")) player.OpenMenus().SetInWindows();
    if (const auto lines = arguments.Value("--chapter-scroll")) player.Tv().Chapters().SetScrolled(Number(*lines));
    if (const auto row = arguments.Value("--chapter-hover")) player.Tv().Chapters().SetHovered(std::atoi(row->c_str()));
    const std::pair<const char*, Lumen::Panel> panels[] = {
        {"--speeds", Lumen::Panel::Speeds}, {"--subtitle-menu", Lumen::Panel::Subtitles}, {"--audio", Lumen::Panel::Tracks}, {"--chapters", Lumen::Panel::Chapters}};
    bool hold = arguments.Has("--controls") || arguments.Has("--context");
    for (const auto& [flag, panel] : panels)
        if (arguments.Has(flag)) hold = true, player.Av().OpenPanel(panel), player.Tv().OpenPanel(panel);
    if (hold) player.Av().Hold(), player.Tv().Hold();
    if (arguments.Has("--scrub")) player.Tv().HoldScrub();
    if (arguments.Has("--context")) player.OpenMenu({420.0, 180.0}, false);
}

void Save(Platform::WindowRenderer& renderer, const std::filesystem::path& png) {
    Image drawn;
    std::string failure;
    if (!renderer.ReadBack(drawn, &failure) || !SavePng(drawn, png.wstring())) std::fprintf(stderr, "LumenCheck: %s was not written: %s\n", png.string().c_str(), failure.c_str());
}

// The content under the window's own layers, for a picture without a window.
App::WindowContent Framed(App::WindowContent content, const std::filesystem::path& assets, Appearance lights) {
    struct Frame {
        explicit Frame(const std::filesystem::path& resources) : assets(resources.wstring()) {}
        App::FrameAssets assets;
        App::TrafficLightsDriver lights{{}, {}};
        Render::Layer body;
        std::unique_ptr<Window::WindowLayers> layers;
    };
    const auto frame = std::make_shared<Frame>(assets);
    frame->lights.OnActivation(true);
    content.layers = [frame, lights, draw = content.layers, titleBar = content.titleBar](Platform::WindowRenderer& renderer, Render::Layer&, Size body, double scale, Appearance appearance, std::string* why) {
        if (!frame->layers) {
            frame->layers = std::make_unique<Window::WindowLayers>(renderer.Context());
            frame->layers->Content().AddSublayer(&frame->body);
        }
        frame->lights.Frame(Seconds());
        Window::WindowLayerState state;
        state.sizePt = body, state.scale = scale, state.dark = appearance == Appearance::Dark, state.fullSizeContent = true;
        state.lightAssets = frame->assets.LightAssets(lights, scale, why);
        if (state.lightAssets == nullptr) return false;
        const auto paint = App::MapToPaint(frame->lights);
        state.lights = std::pair{paint.window, paint.buttons};
        frame->layers->Update(renderer.Layers(), state);
        Components::SetLayerFrame(frame->body, {0.0, 0.0, body.width, body.height});
        if (!draw(renderer, frame->body, body, scale, appearance, why)) return false;
        frame->layers->SetReveal(titleBar ? titleBar() : 1.0);
        return true;
    };
    content.released = [frame, released = content.released] {
        if (released) released();
        frame->layers.reset();
    };
    return content;
}

// The picture at `png` cut to the window's corners, with its rim, over its shadow.
bool FramePicture(const std::filesystem::path& png, double scale, Appearance appearance, std::string* error) {
    Window::FrameLayers layers;
    layers.body = LoadPng(png.wstring(), error);
    Image& body = layers.body;
    if (body.width == 0) return false;
    const Platform::ShadowImage shadow = App::PaintShadow({.bodyWidthPx = body.width, .bodyHeightPx = body.height, .scale = scale, .active = true, .timeSeconds = 0.0}, appearance);
    if (shadow.shadow.width == 0) return *error = "the window's shadow was not painted", false;
    layers.shadow = shadow.shadow, layers.marginPx = shadow.marginPx;
    const std::vector<float> mask = Material::BodyMask(body.width, body.height, scale);
    const Image rim = shadow.borderWidthPt > 0.0 ? Material::CornerBorderImage(scale, shadow.borderWidthPt) : Image{};
    // The rim's corners are the image's, its edges the image's middle row and column.
    const auto from = [&](int at, int length) { return at < rim.width / 2 ? at : at >= length - rim.width / 2 ? rim.width - (length - at) : rim.width / 2; };
    for (int y = 0; y < body.height; ++y)
        for (int x = 0; x < body.width; ++x) {
            float* const pixel = &body.rgba[4 * (static_cast<std::size_t>(y) * static_cast<std::size_t>(body.width) + static_cast<std::size_t>(x))];
            if (rim.width > 0) {
                const std::size_t at = static_cast<std::size_t>(from(y, body.height)) * static_cast<std::size_t>(rim.width) + static_cast<std::size_t>(from(x, body.width));
                const float cover = rim.rgba[4 * at + 3] * static_cast<float>(shadow.borderAlpha), white = shadow.borderWhite ? cover : 0.0f;
                for (int c = 0; c < 3; ++c) pixel[c] = pixel[c] * (1.0f - cover) + white;
                pixel[3] = pixel[3] * (1.0f - cover) + cover;
            }
            const float inside = mask[static_cast<std::size_t>(y) * static_cast<std::size_t>(body.width) + static_cast<std::size_t>(x)];
            for (int c = 0; c < 4; ++c) pixel[c] *= inside;
        }
    return SavePng(Window::Flatten(layers), png.wstring()) || (*error = png.string() + " was not written", false);
}

int Dump(const App::Arguments& arguments, Lumen::Player& player, const std::filesystem::path& assets, App::WindowContent content, std::string* error) {
    const bool framed = arguments.Has("--framed");
    if (framed) player.SetTitleBar({}), content = Framed(std::move(content), assets, arguments.Value("--lights").value_or("") == "dark" ? Appearance::Dark : Appearance::Light);
    const int code = App::DumpContent(arguments, assets, std::move(content), player.Body(), "LumenCheck");
    if (code != 0 || !framed) return code;
    const auto scale = arguments.Value("--scale");
    return FramePicture(*arguments.Value("--dump"), scale ? Number(*scale) : 1.0, arguments.Theme(), error) ? 0 : 1;
}

int RunInWindow(const App::Arguments& arguments, Lumen::Player& player, std::string* error) {
    App::WindowOptions options;
    options.activates = false;
    App::WindowContent content = player.Content();
    if (const auto named = arguments.Value("--capture")) {
        const std::filesystem::path png = *named;
        options.drawsCovered = true;
        content.layers = [&arguments, &player, png, after = std::atoi(arguments.Value("--after").value_or("100").c_str()), draw = content.layers, frames = 0](Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance,
                                                                           std::string* why) mutable {
            if (++frames == after) {
                if (Platform::WindowRenderer* const popup = arguments.Has("--popups") || arguments.Has("--chapters") ? player.Host()->PopupRenderer(0, why) : nullptr)
                    Save(*popup, std::filesystem::path(png).replace_extension(".popup.png"));
                Save(renderer, png);
            }
            return draw(renderer, parent, body, scale, appearance, why);
        };
        // The frames come though nothing moves.
        content.moving = [] { return true; };
    }
    if (const auto address = arguments.Value("--add-on")) player.AddOns().Look(*address);
    if (const auto pane = arguments.Value("--settings")) {
        if (const auto png = arguments.Value("--capture")) player.Settings().Capture(std::filesystem::path(*png).replace_extension(".settings.png"));
        player.Settings().Open(false, *pane);
    }
    const double began = Seconds();
    const int code = player.Run(std::move(options), std::move(content), error);
    if (arguments.Has("--timing") && player.HasFilm()) {
        std::fprintf(stderr, "Lumen: the film was at %.2f s after %.2f s, at a speed of %g\n", player.Film().Position(), Seconds() - began, player.Film().Rate());
        Timing::PrintTable(stderr);
    }
    return code;
}

} // namespace

int main(int argc, char** argv) {
    const App::Arguments arguments(argc, argv);
    const auto film = Lumen::FileArgument(argc, argv);
    const std::filesystem::path assets = Lumen::FindAssets();
    const auto start = arguments.Value("--start");
    const auto address = arguments.Value("--address");
    if ((!film && !start && !address) || assets.empty()) return std::fprintf(stderr, "LumenCheck: <film>, with Assets from ExtractApple\n"), 2;
    Timing::SetEnabled(arguments.Has("--timing"));
    std::string error;
    // Kept apart from the person's, and asked of this machine alone.
    const auto torrents = [&arguments] {
        if (const auto folder = arguments.Value("--torrents")) Lumen::Photon::KeepTorrentsIn({.folder = *folder, .listen = "127.0.0.1:0", .abroad = false}), Lumen::Photon::PlayTorrents(true);
    };
    torrents();
    const std::unique_ptr<Lumen::Player> player = start ? Lumen::Player::Start(assets, arguments.Has("--remember")) : Lumen::Player::Open(address ? Lumen::Place{{}, {*address, {}}, Lumen::Photon::IsMagnet(*address) ? "" : "From an address"} : Lumen::Place{.file = *film}, assets, arguments.Has("--remember"), &error);
    if (start == "library") player->Browse(true);
    else if (start) Lumen::ChooseStartLayout(*start == "light" ? Lumen::StartLayout::Light : *start == "shelf" ? Lumen::StartLayout::Shelf : Lumen::StartLayout::Stage);
    if (!player) return std::fprintf(stderr, "LumenCheck: %s\n", error.c_str()), 1;
    torrents();   // the player read the person's own
    if (player->HasFilm()) PrepareFilm(arguments, player->Film()), PreparePlayer(arguments, *player);
    else if (arguments.Has("--context")) player->OpenMenu({420.0, 180.0}, false);
    if (arguments.Has("--leave")) player->Leave();
    if (const auto next = arguments.Value("--then")) player->Change(*next);
    if (arguments.Has("--add-ons-pane")) {
        constexpr Size kPane{520.0, 760.0};   // about what the settings window gives one
        return App::DumpContent(arguments, assets, App::ViewContent(assets, Runtime::Element(Lumen::Photon::AddOnsPane{&player->AddOns()})), kPane, "LumenCheck");
    }
    App::WindowContent content = player->Content();
    if (const auto file = arguments.Value("--drag")) content.drop(Platform::DropPhase::Enter, {}, {*file}, {});
    if (const auto file = arguments.Value("--drop")) std::fprintf(stderr, "drop: %s\n", content.drop(Platform::DropPhase::Drop, {}, {*file}, {}) ? "taken" : "refused");
    std::fflush(stderr);
    const int code = arguments.Value("--dump") ? Dump(arguments, *player, assets, std::move(content), &error) : RunInWindow(arguments, *player, &error);
    if (arguments.Value("--dump")) player->Remember();
    if (arguments.Has("--state") && player->HasFilm()) PrintState(player->Film());
    if (code != 0) std::fprintf(stderr, "LumenCheck: %s\n", error.c_str());
    return code;
}

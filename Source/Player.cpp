#include "Player.h"

#include "Controls/Look.h"
#include "Controls/Ramp.h"
#include "Media/Card.h"
#include "Media/Kinds.h"
#include "Pace.h"
#include "Photon/AddOnsPane.h"
#include "Photon/Kept.h"
#include "Photon/Torrents.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/SegmentedControl.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Platform/Clipboard.h>
#include <Glassier/Platform/FileChooser.h>
#include <Glassier/Symbol/Name.h>
#include <Glassier/UI.h>
#include <GlassierApp/App.h>

#include <algorithm>
#include <functional>
#include <string_view>
#include <thread>
#include <utility>

namespace Lumen {

using namespace Glassier;

namespace {

// What the dialog offers and a drop is taken for: the containers people keep films and sounds in, of those FFmpeg reads.
// A folder's path in a row's room: the drive and the last name when it is long.
std::string ShortPath(const std::string& folder) {
    constexpr std::size_t kRoom = 36;
    const std::filesystem::path path = PathOf(folder);
    const std::filesystem::path name = path.has_filename() ? path.filename() : path.parent_path().filename();
    return folder.size() <= kRoom ? folder : PathText(path.root_path() / PathOf("\xE2\x80\xA6") / name);
}

// The settings window's Player pane: the controls' style, AVKit's or the TV app's, and what is shown without a film. The player's
// window's thread reads them.
struct PlayerPane {
    std::shared_ptr<std::atomic<bool>> tv;
    std::function<void()> changed, foldersChanged;
    Runtime::State<int> style = 0, startLayout = 0, folders = 0, playsOn = 0;
    Runtime::Element body() {
        using namespace Components;
        const auto choose = [tv = tv, changed = changed, style = style](int index) mutable {
            *tv = index == 1;
            style.Set(index);
            if (changed) changed();
        };
        const auto start = [changed = changed, startLayout = startLayout](int index) {
            ChooseStartLayout(static_cast<StartLayout>(index));
            startLayout.Set(index);
            if (changed) changed();
        };
        const auto on = [playsOn = playsOn](bool next) {
            SetPlaysOn(next);
            playsOn.Set(*playsOn + 1);
        };
        (void)*folders, (void)*playsOn;
        std::vector<FormRowSpec> kept;
        for (const std::string& folder : KeptFolders())
            kept.push_back(FormRow(ShortPath(folder), PushButton("Remove", [folder, foldersChanged = foldersChanged, folders = folders] {
                std::vector<std::string> left = KeptFolders();
                std::erase(left, folder);
                KeepFolders(left);
                folders.Set(*folders + 1);
                if (foldersChanged) foldersChanged();
            })));
        if (kept.empty()) kept.push_back(FormRow("Add one in the Library", Components::Text("None", 13.0, HierarchicalLevel::Secondary)));
        return GroupedFormView({FormSection(std::nullopt, {FormRow("Controls", SegmentedControl({"AVKit", "TV"}, *tv ? 1 : 0, choose)),
                                                           FormRow("Start Screen", SegmentedControl({"Stage", "Shelf", "Light"}, static_cast<int>(ChosenStartLayout()), start)),
                                                           FormRow("Play Next Episode", Components::Switch(PlaysOn(), on))}),
                                FormSection("Library Folders", std::move(kept))});
    }
    bool operator==(const PlayerPane& other) const { return tv == other.tv; }
};

} // namespace

struct Player::Inbox {
    std::mutex mutex;
    Player* player = nullptr;      // null once it is gone
    std::size_t asked = 0;         // the last film asked for
    bool choosing = false;
    std::shared_ptr<Media> media;  // the film that waits
    Place place;
    std::stop_source opening;      // the film's that is being opened
    std::optional<std::string> refusal;   // for the catalogue: why its film did not open; empty: it is no longer wanted
    bool leaving = false;          // the start screen is asked for
    bool folders = false;          // the person's folders changed
};

std::filesystem::path FindAssets() {
    std::filesystem::path found = App::FindAssets();
    if (found.empty() && std::filesystem::exists(LUMEN_ASSETS_HINT)) found = LUMEN_ASSETS_HINT;
    return found;
}

namespace {

// The magnet link on the clipboard, if that is what is there.
std::string CopiedMagnet() {
    std::string text = Platform::ClipboardText();
    const std::size_t from = text.find_first_not_of(" \t\r\n");
    if (from == std::string::npos || !Photon::IsMagnet(std::string_view(text).substr(from))) return {};
    return text.substr(from, text.find_first_of(" \t\r\n", from) - from);
}

} // namespace

std::optional<std::filesystem::path> ChooseFilm() {
    std::string error;
    std::vector<std::string> extensions = PlayableExtensions();
    extensions.emplace_back("torrent");
    const std::optional<std::filesystem::path> film = Platform::ChooseFile("Films", extensions, &error);
    if (!film && !error.empty()) App::ReportFailure("Lumen", error);
    return film;
}

std::unique_ptr<Player> Player::Open(const Place& film, const std::filesystem::path& assets, bool remembers, std::string* error) {
    std::future<std::shared_ptr<void>> device = StartWindowDevice();
    std::shared_ptr<Media> media = Media::Open(film, {}, error);
    if (!media) return nullptr;
    std::unique_ptr<Player> player(new Player(assets, remembers));
    player->device_ = std::move(device);
    player->showing_ = player->Make(std::move(media), film);
    return player;
}

std::unique_ptr<Player> Player::Start(const std::filesystem::path& assets, bool remembers) {
    std::unique_ptr<Player> player(new Player(assets, remembers));
    player->device_ = StartWindowDevice();
    player->ShowFilms();
    return player;
}

Player::Player(std::filesystem::path assets, bool remembers) : assets_(std::move(assets)), remembers_(remembers), inbox_(std::make_shared<Inbox>()), menus_(std::make_shared<Menus>(assets_)),
      addOns_(std::make_unique<Photon::AddOns>([this] {
          if (settings_) settings_->Refresh();
          Redraw();
      })),
      note_(assets_),
      start_(assets_, {[this](const Seen& film) { film.from ? Change(Photon::Wanted{*film.from}) : Change(PathOf(film.path)); }, [this] { GiveUp(); }, [this] { Choose(); }, [this] { Browse(true); }, [this] { Redraw(); }}),
      catalogue_(assets_, *addOns_, {[this](const std::filesystem::path& film, bool fromStart) {
                               if (std::optional<Seen> seen = fromStart ? library_.Find(PathText(film)) : std::nullopt) seen->position = 0.0, library_.Remember(std::move(*seen));
                               Change(film);
                           },
                           [this](Photon::Wanted film) { Change(std::move(film)); }, [this] { GiveUp(); }, [this] { ChooseFolder(); }, [this](Components::MenuRequest request) { menus_->Ask(std::move(request)); },
                           [this] { addOns_->Turn(std::string(Photon::kCinemeta), true); }, [this] { Redraw(); }}) {
    inbox_->player = this;
    if (const std::filesystem::path data = App::DataFolder(); !data.empty()) Photon::KeepIn(data / "Lumen" / "Answers"), Photon::KeepTorrentsIn({.folder = data / "Lumen" / "Torrents"});
    Photon::ReadTorrentsChoice();
    stage_->FollowSaved();
    // The settings window: System Settings' Appearance pane (the appearance and the Liquid Glass) and the player's own.
    std::vector<App::SidebarPane> panes;
    for (App::SidebarPane& pane : App::SettingsPanes())
        if (pane.builtIn == 0) panes.push_back(std::move(pane));
    App::SidebarPane own;
    own.title = "Player", own.symbol = "play.rectangle"_symbol;
    own.enclosureLight = {0.0f, 122 / 255.0f, 1.0f, 1.0f}, own.enclosureDark = {10 / 255.0f, 132 / 255.0f, 1.0f, 1.0f};
    own.detail = [this] { return Runtime::Element(PlayerPane{tvStyle_, [this] { Redraw(); }, [this] { ReadFolders(); }}); };
    panes.push_back(std::move(own));
    App::SidebarPane addOns;
    addOns.title = "Add-ons", addOns.symbol = "puzzlepiece.extension.fill"_symbol;
    addOns.enclosureLight = {88 / 255.0f, 86 / 255.0f, 214 / 255.0f, 1.0f}, addOns.enclosureDark = {94 / 255.0f, 92 / 255.0f, 230 / 255.0f, 1.0f};
    addOns.detail = [this] { return Runtime::Element(Photon::AddOnsPane{addOns_.get(), [this] { settings_->Refresh(); }}); };
    panes.push_back(std::move(addOns));
    settings_ = std::make_unique<App::SettingsWindow>(assets_, stage_, std::move(panes));
}

// The settings window's thread and those that open films call the player: they are done with it before it goes.
Player::~Player() {
    settings_->Close(), addOns_->Close();
    const std::lock_guard<std::mutex> lock(inbox_->mutex);
    inbox_->player = nullptr;
}

Size Player::Body() const {
    constexpr Size kStart{1280.0, 720.0};
    return showing_ ? showing_->Body() : kStart;
}

std::unique_ptr<Showing> Player::Make(std::shared_ptr<Media> media, Place film) {
    const bool remote = film.Remote(), fromStart = film.fromStart;
    const std::string kept = film.film ? film.film->Key() : remote ? std::string() : PathText(film.file);
    auto made = std::make_unique<Showing>(std::move(media), std::move(film), menus_, assets_, [this] { Redraw(); });
    // What comes from an address with no length is no film to go back into: a channel.
    made->keeps = !kept.empty() && (!remote || made->media->Duration() > 0.0);
    if (std::optional<Seen> seen = remembers_ && made->keeps ? library_.Find(kept) : std::nullopt) {
        // A server that has not the film yet may send a short one that says so: where the film was left stays.
        if (remote && made->media->Duration() < seen->duration * 0.5) made->keeps = false;
        if (fromStart) seen->position = 0.0;
        if (made->keeps) made->TakeUp(*seen);
    }
    if (remote && made->place.film) made->AskSubtitles(addOns_->Active(), remembers_ ? SubtitlesFor(*made->place.film, library_.Films()) : std::nullopt);
    made->next = std::make_unique<UpNext>(*made->media, made->place, addOns_->Active(), assets_,
                                          UpNext::Actions{[this](const Following& next, bool byItself) {
                                                              if (byItself) ++run_.episodes;
                                                              next.wanted ? Change(*next.wanted) : Change(next.file, true);
                                                          },
                                                          [this] { return GoesOn(run_, Now()); }, [this] { GiveUp(); }, [this] { Redraw(); }});
    made->skip = std::make_unique<SkipButton>(*made->media, made->place, assets_, [this] { Redraw(); });
    for (Style* const style : {static_cast<Style*>(&made->av), static_cast<Style*>(&made->tv)}) style->SetTitleBar(titleBar_), style->SetHost(host_);
    return made;
}

void Player::Change(const std::filesystem::path& film, bool told) { OpenNext(inbox_, film, told); }

void Player::OpenNext(const std::shared_ptr<Inbox>& inbox, const std::filesystem::path& film, bool told) {
    OpenNext(inbox, [film](std::stop_token stop, Place* place, std::string* why) -> std::shared_ptr<Media> {
        place->file = film;
        if (std::error_code failed; !std::filesystem::exists(film, failed)) return *why = "The file is no longer there.", nullptr;
        if (Photon::IsTorrentFile(film)) {
            const std::string magnet = Photon::MagnetOf(film, why);
            if (magnet.empty()) return nullptr;
            *place = {.address = {magnet, {}}};
        }
        return Media::Open(*place, std::move(stop), why);
    }, told);
}

void Player::OpenLink(std::string magnet) {
    OpenNext(inbox_, [magnet = std::move(magnet)](std::stop_token stop, Place* place, std::string* why) {
        *place = {.address = {magnet, {}}};
        return Media::Open(*place, std::move(stop), why);
    }, false);
}

void Player::Change(Photon::Wanted film, bool told) {
    if (remembers_) GoOnWith(film.film, library_.Films());
    OpenNext(inbox_, [film = std::move(film), addOns = addOns_->Active()](std::stop_token stop, Place* place, std::string* why) -> std::shared_ptr<Media> {
        constexpr std::size_t kTried = 4;   // of the streams found: a link may have expired, or be no film
        const Photon::FoundStreams found = Photon::FindStreams(addOns, film, stop);
        *why = found.why;
        for (std::size_t i = 0; i < found.streams.size() && i < kTried && !stop.stop_requested(); ++i) {
            const Photon::Stream& stream = found.streams[i];
            *place = {{}, Photon::AddressOf(stream), film.film.Words(), film.film, stream, film.fromStart};
            place->film->file = Photon::FileOf(stream), place->film->group = stream.bingeGroup;
            std::string refused;
            if (std::shared_ptr<Media> media = Media::Open(*place, stop, &refused)) return media;
            if (why->empty()) *why = std::move(refused);   // the likeliest one's
        }
        return nullptr;
    }, told);
}

void Player::GiveUp() {
    const std::lock_guard<std::mutex> lock(inbox_->mutex);
    ++inbox_->asked, inbox_->opening.request_stop();
}

void Player::OpenNext(const std::shared_ptr<Inbox>& inbox, Opens open, bool told) {
    std::size_t number = 0;
    std::stop_token stop;
    {
        const std::lock_guard<std::mutex> lock(inbox->mutex);
        number = ++inbox->asked;
        inbox->opening.request_stop(), inbox->opening = {};
        stop = inbox->opening.get_token();
        inbox->refusal = told ? std::nullopt : std::optional<std::string>("");   // a file takes the place of what the catalogue waits for
    }
    std::thread([inbox, open = std::move(open), stop = std::move(stop), number, told] {
        std::string error;
        Place place;
        std::shared_ptr<Media> media = open(stop, &place, &error);
        {
            const std::lock_guard<std::mutex> lock(inbox->mutex);
            if (inbox->player == nullptr || inbox->asked != number) return;
            if (media) {
                inbox->media = std::move(media), inbox->place = std::move(place);
                inbox->opening = {};   // the film goes by the old one, which no one stops any more
                inbox->player->Redraw();
                return;
            }
            if (told) {
                inbox->refusal = std::move(error);
                inbox->player->Redraw();
                return;
            }
        }
        App::ReportFailure("Lumen", error);
    }).detach();
}

void Player::Leave() {
    {
        const std::lock_guard<std::mutex> lock(inbox_->mutex);
        ++inbox_->asked, inbox_->opening.request_stop();   // a film on its way is no longer wanted
        inbox_->media.reset(), inbox_->leaving = true;
    }
    Redraw();
}

void Player::TakeNext(Render::Layer& parent) {
    // What is open over this film holds on to it: the next one waits until it closes.
    if (menus_->Open() || (showing_ && showing_->tv.Chapters().Open())) return;
    std::shared_ptr<Media> media;
    Place place;
    {
        const std::lock_guard<std::mutex> lock(inbox_->mutex);
        const bool leaving = std::exchange(inbox_->leaving, false) && showing_;
        if (!inbox_->media && !leaving) return;
        media = std::exchange(inbox_->media, nullptr), place = std::exchange(inbox_->place, {});
    }
    Remember();
    if (showing_) volume_ = showing_->media->Volume(), muted_ = showing_->media->Muted();
    // The next episode is seen as this one was: at its speed, in the window as it is.
    const bool goesOn = media && showing_ && showing_->next->Opening();
    std::unique_ptr<Showing> next;
    if (media) {
        media->SetVolume(volume_), media->SetMuted(muted_);
        if (goesOn) media->SetRate(showing_->media->Rate());
        next = Make(std::move(media), std::move(place));
        catalogue_.Refused({}), start_.Refused({});
    }
    Components::ArrangeSublayers(parent, {});
    note_.Release();
    if (showing_) showing_->Release();
    else start_.Release(), catalogue_.Release();
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        std::swap(showing_, next);
    }
    next.reset(), phases_ = {};
    if (!goesOn) run_ = {0, Now()};
    if (showing_) Remember();   // it is the last film played from now on
    else ShowFilms();
    if (host_ != nullptr && !goesOn && !host_->IsFullScreen() && !host_->IsZoomed()) host_->ResizeBody(Body());
}

void Player::ShowFilms() {
    constexpr std::size_t kStart = 50;   // what the start screen offers
    std::vector<Seen> films = remembers_ ? library_.Films() : std::vector<Seen>();
    if (!browsing_ && films.size() > kStart) films.resize(kStart);
    if (browsing_) catalogue_.Show(films);
    else start_.Show(films);
}

void Player::Browse(bool catalogue) {
    if (browsing_ == catalogue) return;
    if (browsing_) catalogue_.GiveUp(), catalogue_.Release();
    else start_.GiveUp(), start_.Release();
    browsing_ = catalogue;
    if (browsing_) catalogue_.Read();
    ShowFilms(), Redraw();
}

void Player::ReadFolders() {
    {
        const std::lock_guard<std::mutex> lock(inbox_->mutex);
        inbox_->folders = true;
    }
    Redraw();
}

void Player::ChooseFolder() {
    {
        const std::lock_guard<std::mutex> lock(inbox_->mutex);
        if (std::exchange(inbox_->choosing, true)) return;
    }
    std::thread([inbox = inbox_] {
        std::string error;
        const std::optional<std::filesystem::path> folder = Platform::ChooseFolder(&error);
        if (folder) KeepFolders(WithFolder(KeptFolders(), PathText(*folder)));
        else if (!error.empty()) App::ReportFailure("Lumen", error);
        const std::lock_guard<std::mutex> lock(inbox->mutex);
        inbox->choosing = false;
        if (!folder || inbox->player == nullptr) return;
        inbox->folders = true;
        inbox->player->Redraw();
    }).detach();
}

void Player::Choose() {
    {
        const std::lock_guard<std::mutex> lock(inbox_->mutex);
        if (std::exchange(inbox_->choosing, true)) return;
    }
    std::thread([inbox = inbox_] {
        const std::optional<std::filesystem::path> film = ChooseFilm();
        {
            const std::lock_guard<std::mutex> lock(inbox->mutex);
            inbox->choosing = false;
        }
        if (film) OpenNext(inbox, *film);
    }).detach();
}

void Player::Remember() {
    if (!remembers_) return;
    std::optional<Seen> now;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (!showing_ || !showing_->keeps) return;
        now = showing_->Now();
    }
    library_.Remember(std::move(*now));
}

App::WindowContent Player::Content() {
    App::WindowContent content;
    content.layers = [this](Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance, std::string* error) {
        return Draw(renderer, parent, body, scale, error);
    };
    content.pointer = [this](const Platform::PointerEvent& event) { return Pointer(event); };
    content.key = [this](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) { return Key(key, phase, modifiers); };
    content.text = [this](const std::string& utf8) {
        if (showing_ || !browsing_) return;
        catalogue_.Text(utf8);
        Redraw();
    };
    content.overText = [this](Point point) { return !showing_ && browsing_ && catalogue_.OverText(point); };
    // On the next episode's page nothing else of the film's shows.
    const auto paged = [this] { return showing_ && showing_->next->Page().Shown(); };
    content.moving = [this, paged] { return lights_.Moving(Now()) || (paged() ? showing_->next->Moving() || menus_->Moving() : (showing_ ? Controls().Moving() : browsing_ ? catalogue_.Moving() : start_.Moving()) || menus_->Moving() || (showing_ && (note_.Moving() || showing_->next->Moving() || showing_->skip->Moving() || showing_->seek.Moving()))); };
    content.wake = [this, paged] { return paged() ? showing_->next->Wake() : showing_ ? Controls().Wake() : browsing_ ? catalogue_.Wake() : start_.Wake(); };
    // The window's buttons leave the film with its controls; the next episode's page and the screens without a film keep them.
    content.titleBar = [this, paged] {
        const double now = Now();
        if (!showing_ || paged()) lights_.Jump(1.0);
        else lights_.To(Controls().Shown() ? 1.0 : 0.0, now);
        return lights_.Value(now);
    };
    content.scroll = [this](const Platform::ScrollEvent& event) { Scroll(event); };
    content.drop = [this](Platform::DropPhase phase, Point, const std::vector<std::string>& files, Runtime::KeyModifiers) { return Drop(phase, files); };
    content.released = [this] { Release(); };
    return content;
}

// Bottom first: the black around the picture, the picture, the subtitles, the controls, what a drag over the window says, the menu.
bool Player::Draw(Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, std::string* error) {
    const double now = Now();
    if (!menus_->Prepare(renderer, error)) return false;
    TakeNext(parent);
    std::vector<Render::Layer*> order;
    if (!(showing_ ? DrawFilm({renderer, body, scale, now}, order, error) : DrawStart({renderer, body, scale, now}, order, error))) return false;
    if (dropping_) {
        Render::Layer* const drop = DrawDrop(renderer, body, scale, error);
        if (drop == nullptr) return false;
        order.push_back(drop);
    }
    order.push_back(&menus_->Update(renderer, body, scale, now));
    Components::ArrangeSublayers(parent, order);
    return true;
}

bool Player::DrawStart(const Stage& stage, std::vector<Render::Layer*>& order, std::string* error) {
    bool changed = false;
    std::optional<std::string> refusal;
    {
        const std::lock_guard<std::mutex> lock(inbox_->mutex);
        changed = browsing_ && std::exchange(inbox_->folders, false), refusal = std::exchange(inbox_->refusal, std::nullopt);
    }
    if (refusal) browsing_ ? catalogue_.Refused(std::move(*refusal)) : start_.Refused(std::move(*refusal));
    if (browsing_) {
        if (changed) catalogue_.Read();
        return catalogue_.Update(stage, order, error);
    }
    Render::Layer* const start = start_.Update(stage, ChosenStartLayout(), error);
    if (start != nullptr) order.push_back(start);
    return start != nullptr;
}

bool Player::DrawFilm(const Stage& stage, std::vector<Render::Layer*>& order, std::string* error) {
    const auto& [renderer, body, scale, now] = stage;
    Media& media = *showing_->media;
    VideoLayer& video = showing_->video;
    black_.SetBackgroundColor(0.0f, 0.0f, 0.0f, 1.0f);
    Components::SetLayerFrame(black_, {0.0, 0.0, body.width, body.height});
    // The decoding starts with the window, on its device when the card can decode there.
    media.Begin(CardDeviceOf(renderer));
    const Size picture{static_cast<double>(media.DisplayWidth()), static_cast<double>(media.DisplayHeight())};
    std::optional<std::string> refusal;
    {
        const std::lock_guard<std::mutex> lock(inbox_->mutex);
        refusal = std::exchange(inbox_->refusal, std::nullopt);
    }
    UpNext& next = *showing_->next;
    if (refusal) next.Refused(std::move(*refusal));
    order.push_back(&black_);
    if (!next.UpdatePage(stage, *tvStyle_, order, error)) return false;
    const Rect full = VideoLayer::Fit(body, picture.width > 0.0 && picture.height > 0.0 ? picture : body);
    film_ = next.Page().Film(full, body, now);
    // On its way to the corner it keeps the picture it has.
    const Rect& made = next.Page().Settled(now) ? film_ : full;
    if (!video.Show(renderer, media.Frame(), {made.width * scale, made.height * scale}, error)) return false;
    video.Place(film_, next.Page().Radius(now));
    if (next.Page().Shown()) {
        if (!media.Ended()) order.push_back(&video.Root());
        return true;
    }
    Style& controls = Controls();
    std::vector<Render::Layer*> over;
    if (!controls.Update(stage, over, error)) return false;
    Render::Layer* const subtitles = showing_->captions.Update(renderer, body, scale, controls.CaptionInset(), error);
    if (subtitles == nullptr) return false;
    order.insert(order.end(), {&video.Root(), subtitles});
    order.insert(order.end(), over.begin(), over.end());
    if (!showing_->skip->Update(stage, controls.Shown(), controls.CardInset(), order, error) || !next.Update(stage, controls.CardInset(), order, error)) return false;
    if (!showing_->seek.Update(stage, controls.OnTimeline(), order, error)) return false;
    return note_.Update(stage, media, order, error);
}

Render::Layer* Player::DrawDrop(Platform::WindowRenderer& renderer, Size body, double scale, std::string* error) {
    if (!drop_) {
        auto made = std::make_unique<Components::ControlLayers>();
        if (!made->SetFonts(renderer.Context(), Asset::SystemFont(assets_), assets_, error)) return nullptr;
        drop_ = std::move(made);
    }
    // A film may be let go here: the window is dimmed and edged in white.
    constexpr double kInset = 10.0, kWidth = 3.0, kCorner = 16.0;
    Components::ControlOverlay dim, edge;
    dim.frame = {0.0, 0.0, body.width, body.height}, dim.color = {0.0f, 0.0f, 0.0f, 0.4f};
    edge.frame = {kInset, kInset, body.width - 2.0 * kInset, body.height - 2.0 * kInset};
    edge.cornerRadius = kCorner, edge.continuous = true, edge.ring = kWidth, edge.color = kSelection.fill;
    drop_->Update(renderer.Layers(), std::vector{dim, edge}, {}, body, scale);
    return &drop_->Root();
}

void Player::Release() {
    menus_->Release(), start_.Release(), catalogue_.Release();
    note_.Release();
    if (showing_) showing_->Release();
    if (drop_) drop_->Release();
    drop_.reset();
}

bool Player::Pointer(const Platform::PointerEvent& event) {
    using Type = Platform::PointerEvent::Type;
    const Runtime::PointerPhase phase = phases_.Of(event);
    if (event.type == Type::Down) run_ = {0, Now()};
    // An open menu takes every event.
    if (menus_->Pointer(phase, event.position)) return true;
    if (event.button != 0 && (event.type == Type::Down || event.type == Type::Up)) {
        // The secondary button opens the film's menu where it was pressed.
        if (event.type == Type::Down && event.button == 1) OpenMenu(event.position, true);
        return true;
    }
    if (showing_) {
        if (!showing_->next->Pointer(phase, event.position, film_) && !showing_->skip->Pointer(phase, event.position)) Controls().Pointer(phase, event.position);
    }
    else if (browsing_) catalogue_.Pointer(phase, event);
    else start_.Pointer(phase, event);
    if (menus_->InWindows()) phases_ = {};
    return true;
}

void Player::Scroll(const Platform::ScrollEvent& event) {
    if (showing_ || menus_->Open()) return;
    if (browsing_) catalogue_.Scroll(event);
    else start_.Scroll(event);
}

bool Player::Drop(Platform::DropPhase phase, const std::vector<std::string>& files) {
    const auto film = std::ranges::find_if(files, [](const std::string& file) { return KindOf(PathOf(file)) != MediaKind::None || Photon::IsTorrentFile(PathOf(file)); });
    const bool taken = film != files.end();
    dropping_ = taken && (phase == Platform::DropPhase::Enter || phase == Platform::DropPhase::Over);
    if (taken && phase == Platform::DropPhase::Drop) Change(PathOf(*film));
    return taken;
}

bool Player::Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    run_ = {0, Now()};
    if (menus_->Key(key, phase)) return true;
    const bool down = phase == Runtime::KeyPhase::Down;
    // Tab changes a film's controls; Control and the comma open the settings.
    if (key == Runtime::Key::Tab && showing_) {
        if (down) *tvStyle_ = !*tvStyle_;
        return true;
    }
    if (key == Runtime::Key::Comma && modifiers.control) {
        if (down) settings_->Open();
        return true;
    }
    if (key == Runtime::Key::O && modifiers.control) {
        if (down) Choose();
        return true;
    }
    if (key == Runtime::Key::V && modifiers.control && down)
        if (std::string copied = CopiedMagnet(); !copied.empty()) return OpenLink(std::move(copied)), true;
    if (showing_ && (showing_->next->Key(key, phase) || showing_->skip->Key(key, phase))) return true;
    return showing_ ? Controls().Key(key, phase, modifiers) : browsing_ ? catalogue_.Key(key, phase, modifiers) : start_.Key(key, phase);
}

void Player::OpenMenu(Point at, bool pressed) {
    using Components::MenuItem;
    // Lumen's own choice of symbols for its own menu.
    const auto item = [](std::string title, std::string symbol, std::function<void()> action, bool checked = false) {
        MenuItem made;
        made.title = std::move(title), made.action = std::move(action), made.checked = checked, made.symbol = std::move(symbol);
        return made;
    };
    Components::MenuRequest request;
    std::vector<MenuItem>& items = request.items;
    if (showing_) {
        const std::shared_ptr<Media> media = showing_->media;
        items.push_back(item(media->Paused() ? "Play" : "Pause", media->Paused() ? "play.fill"_symbol : "pause.fill"_symbol, [media] { media->SetPaused(!media->Paused()); }));
        if (media->HasSound())
            items.push_back(item(media->Muted() ? "Unmute" : "Mute", media->Muted() ? "speaker.wave.2.fill"_symbol : "speaker.slash.fill"_symbol, [media] { media->SetMuted(!media->Muted()); }));
        MenuItem speed = item("Playback Speed", "gauge.with.dots.needle.67percent"_symbol, {});
        for (const double rate : Components::TvDefaultSpeeds())
            speed.submenu.push_back(item(Components::TvSpeedTitle(rate), {}, [media, rate] { media->SetRate(rate); }, media->Rate() == rate));
        items.push_back(std::move(speed));
        if (const std::vector<std::string> names = SoundTrackNames(*media); names.size() > 1) {
            MenuItem audio = item("Audio", "waveform"_symbol, {});
            for (std::size_t i = 0; i < names.size(); ++i) audio.submenu.push_back(item(names[i], {}, [media, i] { media->SetSoundTrack(i); }, media->HeardSoundTrack() == i));
            items.push_back(std::move(audio));
        }
        if (const Components::SubtitleChoices choices = SubtitleChoicesOf(*media); !choices.tracks.empty()) {
            MenuItem subtitles = item("Subtitles", "captions.bubble"_symbol, {});
            subtitles.submenu = Components::SubtitleRows(choices, [media](std::optional<std::size_t> track) { media->SetSubtitles(track); });
            ArrangeLanguages(subtitles.submenu, *media);
            items.push_back(std::move(subtitles));
        }
    }
    if (showing_ && showing_->next->Next()) items.push_back(item("Next Episode", "forward.end.fill"_symbol, [this] {
        if (showing_) showing_->next->Play(), Redraw();
    }));
    if (host_ != nullptr) {
        const bool full = host_->IsFullScreen();
        items.push_back(item(full ? "Exit Full Screen" : "Enter Full Screen", full ? "arrow.down.right.and.arrow.up.left"_symbol : "arrow.up.left.and.arrow.down.right"_symbol, [host = host_] { host->ToggleFullScreen(); }));
    }
    if (!items.empty()) items.push_back(MenuItem::Separator());
    MenuItem open = item("Open\xE2\x80\xA6", "folder"_symbol, [this] { Choose(); });
    open.keyEquivalent = "Ctrl+O";
    items.push_back(std::move(open));
    if (std::string copied = CopiedMagnet(); !copied.empty()) {
        MenuItem link = item("Open Copied Magnet Link", "link"_symbol, [this, copied] { OpenLink(copied); });
        link.keyEquivalent = "Ctrl+V";
        items.push_back(std::move(link));
    }
    if (std::vector<MenuItem> films = RecentItems(); !films.empty()) {
        MenuItem recent = item("Open Recent", "clock"_symbol, {});
        recent.submenu = std::move(films);
        items.push_back(std::move(recent));
    }
    if (!showing_) items.push_back(item(browsing_ ? "Start Screen" : "Library", browsing_ ? "play.rectangle"_symbol : "books.vertical"_symbol, [this] { Browse(!browsing_); }));
    if (showing_) {
        items.push_back(item("Close Film", "xmark"_symbol, [this] { Leave(); }));
        items.push_back(MenuItem::Separator());
        MenuItem style = item("Controls", "slider.horizontal.3"_symbol, {});
        style.submenu.push_back(item("AVKit", {}, [this] { SetTvStyle(false); }, !*tvStyle_));
        style.submenu.push_back(item("TV", {}, [this] { SetTvStyle(true); }, *tvStyle_));
        items.push_back(std::move(style));
    }
    items.push_back(MenuItem::Separator());
    MenuItem settings = item("Settings\xE2\x80\xA6", "gearshape"_symbol, [this] { settings_->Open(); });
    settings.keyEquivalent = "Ctrl+,";
    items.push_back(std::move(settings));
    request.at = at, request.pressed = pressed;
    menus_->Ask(std::move(request));
}

std::vector<Components::MenuItem> Player::RecentItems() {
    using Components::MenuItem;
    constexpr std::size_t kShown = 10;
    std::vector<MenuItem> items;
    if (!remembers_) return items;
    const std::string current = !showing_ ? std::string() : showing_->place.film ? showing_->place.film->Key() : PathText(showing_->place.file);
    for (const Seen& film : library_.Films()) {
        if (film.Key() == current || items.size() == kShown) continue;
        MenuItem made;
        made.title = film.title, made.action = [this, film] {
            if (!film.from) Change(PathOf(film.path));
            else if (!showing_ && !browsing_) start_.Open(film.Key());   // it says how the opening goes
            else Change(Photon::Wanted{*film.from}, false);
        };
        items.push_back(std::move(made));
    }
    if (items.empty()) return items;
    items.push_back(MenuItem::Separator());
    MenuItem clear;
    clear.title = "Clear Menu", clear.action = [this] {
        library_.Clear();
        if (!showing_) ShowFilms(), Redraw();
    };
    items.push_back(std::move(clear));
    return items;
}

void Player::SetHost(Platform::WindowHost* host) {
    const std::lock_guard<std::mutex> lock(mutex_);
    host_ = host;
    menus_->SetHost(host);
    if (showing_) showing_->av.SetHost(host), showing_->tv.SetHost(host);
}

void Player::Redraw() {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (host_ != nullptr) host_->RequestFrame();
}

void Player::Pace(const std::atomic<bool>& stop) {
    constexpr double kLook = 0.02;   // how often a paused or starved film is looked at again
    constexpr double kKeep = 30.0;   // how often a film's place is kept while it plays
    double kept = Now();
    bool paused = true, ended = false;
    NetworkNote::Kind told = NetworkNote::Kind::None;
    std::size_t subtitles = 0;
    while (!stop) {
        std::shared_ptr<Media> media;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (showing_) media = showing_->media;
        }
        if (!media) {
            Rest(kLook);
            continue;
        }
        const std::optional<double> due = media->UntilNextPicture();
        if (const NetworkNote::Kind kind = NetworkNote::KindOf(*media); std::exchange(told, kind) != kind) Redraw();
        if (const std::size_t now = media->SubtitlesRevision(); std::exchange(subtitles, now) != now) Redraw();
        if (const bool now = media->Ended(); std::exchange(ended, now) != now) Redraw();   // the next episode begins
        const bool was = std::exchange(paused, media->Paused());
        if ((paused && !was) || (!paused && Now() - kept >= kKeep)) Remember(), kept = Now();
        Rest(std::min(due.value_or(kLook), kLook));
        if (!due || *due > kLook) continue;
        Redraw();
        // The frame takes the picture; until it has, the same one would be due again at once.
        Rest(0.002);
    }
}

void Player::SetTitleBar(const Window::TitlebarToolbar& toolbar) {
    titleBar_ = Window::TitleBarHeightOf(toolbar);
    start_.SetTitleBar(titleBar_), catalogue_.SetTitleBar(titleBar_);
    if (showing_)
        for (Style* const style : {static_cast<Style*>(&showing_->av), static_cast<Style*>(&showing_->tv)}) style->SetTitleBar(titleBar_);
}

int Player::Run(App::WindowOptions options, App::WindowContent content, std::string* error) {
    options.program = "Lumen";
    options.body = Body();
    options.pictureContent = true;
    options.stage = stage_, options.backdrop = false;
    options.hosted = [this](Platform::WindowHost* host) { SetHost(host); };
    SetTitleBar(options.toolbar);
    std::atomic<bool> stop{false};
    std::thread pacer([&] { Pace(stop); });
    const int code = App::RunWindow(assets_, options, std::move(content), error);
    stop = true;
    pacer.join();
    Remember();
    settings_->Close();
    return code;
}

} // namespace Lumen

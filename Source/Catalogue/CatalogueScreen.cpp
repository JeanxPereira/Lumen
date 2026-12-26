#include "Catalogue/CatalogueScreen.h"

#include "Catalogue/FileName.h"
#include "Catalogue/Shelf.h"
#include "Catalogue/Told.h"
#include "Controls/Ramp.h"
#include "Photon/Kept.h"
#include "Photon/Version.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/ContentUnavailableView.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/SidebarList.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Material/SdfEffect/RoundedCorners.h>
#include <Glassier/Platform/Preferences.h>
#include <Glassier/Runtime/Animation.h>
#include <Glassier/Symbol/Name.h>
#include <Glassier/UI.h>
#include <GlassierApp/App.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>
#include <set>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace Lumen {

using namespace Glassier;

enum class Section { Home, Films, Shows, Search };

struct CatalogueModel {
    std::shared_ptr<const std::vector<Title>> titles = std::make_shared<const std::vector<Title>>();
    std::vector<Seen> films;   // the last played first
    std::unordered_map<std::string, std::size_t> seenAt, titleOf;   // a film's place in those played, by its key, and a file's title's in the titles
    std::vector<std::size_t> next;                                  // the video each title goes on with
    bool reading = true;
    Section section = Section::Home;
    std::string title;         // the id of the one whose page is shown; empty: the section's
    std::string listing;       // the add-on's catalogue under it, shown whole; empty: the section's page
    std::shared_ptr<const Title> told;      // the title shown when it is an add-on's
    Photon::Listings listings;              // the add-ons' catalogues
    std::string words;                      // what is searched, as it was typed
    Photon::Listings found;                 // what the add-ons have of it
    bool searching = false, focusSearch = false;   // they are asked; the field takes the keys at the next frame
    std::vector<std::string> silent;        // the add-ons that failed at it
    std::function<void()> find;             // asks them
    std::map<std::string, std::size_t> ownBy;   // the person's titles by IMDb's id and by name and year
    std::map<std::string, double> turned;   // where each shelf was turned to, for one that is described again
    Size body;
    double top = 0.0;          // the title bar's height
    double scale = 1.0;
    std::map<std::string, std::shared_ptr<Components::ScrollModel>> scrolls;   // a page's place, kept while others are shown
    std::map<std::string, std::shared_ptr<const Still>> known;                 // what each file is made of, read with its pictures (these let go)
    CatalogueScreen::Actions actions;
    std::shared_ptr<const Photon::Meta> toldBy;            // what the title told was made whole with; null: only its catalogue's words are there
    enum class Rest { Asked, Unknown, Off, Coming };       // of a title with only those: Off: Cinemeta, which may know it, is; Coming: it was turned on
    Rest rest = Rest::Asked;
    std::function<void(const std::string& type, const std::string& id)> look;   // asks what is told of an add-on's title
    std::map<std::string, Photon::Film> after;   // what a show of the add-ons goes on with, by the key of its last episode seen
    // The add-on's film being opened, by its key, and the one that did not with the reason.
    std::string opening, refused, why;
    std::optional<Photon::Wanted> choosing;                 // the film whose versions are shown, over the page it was asked for on
    std::shared_ptr<const Photon::StreamList> versions = std::make_shared<const Photon::StreamList>();
    std::optional<Photon::Sharpness> sharp;                 // the versions shown are these alone, of any film that has some; none: all
    std::string chosen;                                     // the address of the one that is being opened or was refused; empty: none was chosen
    std::function<void(const std::string& video)> choose;   // the versions of a video of the title told
    std::function<void(Photon::Film)> chooseOf;             // of one played before, or the one after it
    std::function<void(const Photon::Stream&)> playVersion;
    std::function<bool(const Title&)> offered;           // whether an add-on may have it
    std::function<void(const std::string& video, bool fromStart)> play;  // a video of the title told
    std::function<void(Photon::Film)> goOn;              // one played before, or the one after it
    std::function<void()> changed, sidebarChanged;

    // The pictures: asked for by the cards as they are described, told to them when they come.
    using Told = std::function<void(std::shared_ptr<const Still>)>;
    Stills* stills = nullptr;
    Stills* fetched = nullptr;
    struct Waiting {
        Stills* from = nullptr;
        std::string key, path;   // the film's, empty for a picture's own file
        Told told;
    };
    std::vector<Waiting> waiting;
    struct Wish {
        Stills* from = nullptr;
        StillRequest request;
        bool ahead = false;   // of a card not in view yet: after all the others
    };
    std::vector<Wish> asked;   // in this frame
    std::deque<std::pair<Stills*, std::string>> kept;

    const Seen* SeenOf(const std::string& key) const {
        const auto seen = seenAt.find(key);
        return seen != seenAt.end() ? &films[seen->second] : nullptr;
    }
    // What is asked of every card, found once when the titles or the films change.
    void Index() {
        seenAt.clear(), titleOf.clear();
        for (std::size_t i = 0; i < films.size(); ++i) seenAt.emplace(films[i].Key(), i);
        for (std::size_t i = 0; i < titles->size(); ++i)
            for (const Video& video : (*titles)[i].videos) titleOf.emplace(video.path, i);
        ownBy.clear();
        for (std::size_t i = 0; i < titles->size(); ++i) {
            if (!(*titles)[i].imdb.empty()) ownBy.emplace((*titles)[i].imdb, i);
            ownBy.emplace(NameOf((*titles)[i]), i);
        }
        next = NextVideos(*titles, films);
    }
    static std::string NameOf(const Title& title) { return (title.kind == Title::Kind::Show ? "show " : "film ") + TitleKey(title.name) + " " + std::to_string(title.year); }
    // The person's own title that an add-on's is; null when it is not in the folders.
    const Title* OwnOf(const Title& one) const {
        auto own = ownBy.find(one.imdb);
        if (own == ownBy.end() || one.imdb.empty()) own = ownBy.find(NameOf(one));
        return own != ownBy.end() ? &(*titles)[own->second] : nullptr;
    }
    std::size_t NextOf(const Title& title) const {
        const std::less<const Title*> before;
        const bool own = !titles->empty() && !before(&title, titles->data()) && before(&title, titles->data() + titles->size());
        return own ? next[static_cast<std::size_t>(&title - titles->data())] : NextVideo(title, films);
    }
    const Photon::Listing* ListingShown() const {
        const auto shown = std::ranges::find(listings, listing, &Photon::Listing::id);
        return !listing.empty() && shown != listings.end() ? shown->get() : nullptr;
    }
    const Title* Shown() const {
        const auto shown = std::ranges::find(*titles, title, &Title::id);
        return shown != titles->end() ? &*shown : told && told->id == title ? told.get() : nullptr;
    }
    const Still* KnownOf(const std::string& path) const {
        const auto read = known.find(path);
        return read != known.end() ? read->second.get() : nullptr;
    }
    double DurationOf(const std::string& key) const {
        if (const Seen* const seen = SeenOf(key); seen != nullptr && seen->duration > 0.0) return seen->duration;
        const Still* const read = KnownOf(key);
        return read != nullptr ? read->duration : 0.0;
    }
    std::shared_ptr<Components::ScrollModel> ScrollOf(const std::string& page) {
        std::shared_ptr<Components::ScrollModel>& scroll = scrolls[page];
        if (!scroll) scroll = std::make_shared<Components::ScrollModel>();
        return scroll;
    }
    // A picture kept beside the films or fetched from its address, covering its place or, with `fit`, whole within it.
    std::shared_ptr<const Still> LookAt(const std::string& file, int width, int height, bool fit, Told told, bool ahead = false) {
        StillRequest request{std::to_string(width) + "x" + std::to_string(height) + (fit ? " within " : " ") + file, PathOf(file), 0.0, width, height, false, 0.0, {}, fit};
        Stills* from = stills;
        if (file.starts_with("https://") || file.starts_with("http://")) {
            request.file.clear(), request.fetch = [file](std::stop_token stop) { return Photon::FetchPicture(file, std::move(stop)); };
            from = fetched;
        }
        return Ask(std::move(request), {}, std::move(told), from, ahead);
    }
    // A film's own, where it was left.
    std::shared_ptr<const Still> Look(const std::string& path, int width, int height, Told told) {
        constexpr double kUnplayed = 0.1;   // a film not begun shows this part of it: its first pictures are often black
        const Seen* const seen = SeenOf(path);
        const double at = seen != nullptr ? ResumeAt(*seen) : 0.0;
        return Ask({std::to_string(width) + "x" + std::to_string(height) + " " + std::to_string(at) + " " + path, PathOf(path), at, width, height, false, at > 0.0 ? 0.0 : kUnplayed}, path, std::move(told), stills);
    }
    std::shared_ptr<const Still> Ask(StillRequest request, const std::string& film, Told told, Stills* from, bool ahead = false) {
        if (std::shared_ptr<const Still> found = from->Find(request.key)) return found;
        waiting.push_back({from, request.key, film, std::move(told)});
        asked.push_back({from, std::move(request), ahead});
        return nullptr;
    }
    // At a frame's end: what it asked for goes before what waits, in the order it stands on the page.
    void AskStills() {
        for (auto one = asked.rbegin(); one != asked.rend(); ++one) one->from->Ask(std::move(one->request), !one->ahead);
        asked.clear();
    }
    void Go(Section to) {
        section = to, listing.clear(), focusSearch = to == Section::Search;
        Open({});
    }
    void SearchFor(std::string typed) {
        if (std::exchange(words, std::move(typed)) == words) return;
        ScrollOf(std::to_string(static_cast<int>(Section::Search)))->SetOffset(0.0);
        find();
        if (changed) changed();
        actions.redraw();
    }
    // The search's page, with nothing over it.
    bool Searches() const { return section == Section::Search && title.empty() && listing.empty() && !choosing; }
    void Back() {
        if (choosing) return Open(title);
        if (title.empty()) listing.clear();
        Open({});
    }
    void OpenListing(std::string id) {
        listing = std::move(id);
        Open({});
    }
    void GiveUp() {
        refused.clear();
        if (std::exchange(opening, {}).empty()) return;
        actions.giveUp();
        if (changed) changed();
    }
    // An add-on's title, as its catalogue tells it until more is.
    void OpenTold(const Photon::Meta& meta) {
        told = std::make_shared<const Title>(TitleOf(meta)), toldBy = nullptr, rest = Rest::Asked;
        if (look) look(meta.type, meta.id);
        Open(told->id);
    }
    // A title's page over the one shown; none: back to that one.
    void Open(std::string id) {
        GiveUp();
        choosing.reset();
        title = std::move(id);
        if (changed) changed();
        if (sidebarChanged) sidebarChanged();
        actions.redraw();
    }
};

namespace {

namespace C = Glassier::Components;
using Runtime::Element;
using Runtime::State;
using namespace Glassier::UI;
using Model = std::shared_ptr<CatalogueModel>;

constexpr double kRatio = 16.0 / 9.0, kPoster = 2.0 / 3.0, kSidebar = 220.0, kRadius = 12.0;
constexpr int kSmallStill = 480, kLargeStill = 1920;
constexpr std::size_t kStillsKept = 80;   // each small one is 2 MB
constexpr std::size_t kShelfMost = 20;
constexpr int kFetchedAtOnce = 8;         // most of a fetch is waiting for the server
constexpr Color kWhite{1.0f, 1.0f, 1.0f, 1.0f}, kBlack{0.0f, 0.0f, 0.0f, 1.0f};
constexpr Color kPlaceholder{27.0f / 255.0f, 22.0f / 255.0f, 26.0f / 255.0f, 1.0f};
constexpr Color kGround{30.0f / 255.0f, 30.0f / 255.0f, 30.0f / 255.0f, 1.0f};
constexpr float kSecondary = 0.55f, kFaded = 0.75f;

Color White(float opacity) { return {1.0f, 1.0f, 1.0f, opacity}; }

enum class Weight { Regular, Medium, Semibold, Bold };
C::ControlOverlay Words(std::string text, double size, const Color& color, Weight weight = Weight::Regular) {
    C::ControlOverlay look;
    look.text = std::move(text), look.pointSize = size, look.color = color;
    look.medium = weight == Weight::Medium, look.semibold = weight == Weight::Semibold, look.bold = weight == Weight::Bold;
    return look;
}
Element Line(std::string text, double size, const Color& color, Weight weight = Weight::Regular) { return C::TextLine(Words(std::move(text), size, color, weight)); }

Element Shown(const std::shared_ptr<const Image>& picture, const std::string& key, double radius = 0.0) {
    C::ControlOverlay look;
    look.picture = picture, look.pictureKey = key, look.cornerRadius = radius, look.continuous = radius > 0.0;
    return C::Picture(std::move(look));
}

Element Rounded(const Color& color, double radius, double ring = 0.0) {
    C::ControlOverlay look;
    look.color = color, look.cornerRadius = radius, look.continuous = true, look.ring = ring;
    return C::Shape(C::ShapeKind::RoundedRectangle, std::move(look));
}

double PageWidth(const CatalogueModel& model) { return std::max(1.0, model.body.width - kSidebar); }

std::string LengthText(double seconds) { return TimeText({{}, {}, 0.0, seconds, 0, std::nullopt, false}); }

using Stop = std::pair<double, double>;
double Along(std::span<const Stop> stops, double t) {
    if (t <= stops.front().first) return stops.front().second;
    for (std::size_t i = 1; i < stops.size(); ++i)
        if (t < stops[i].first) return std::lerp(stops[i - 1].second, stops[i].second, (t - stops[i - 1].first) / (stops[i].first - stops[i - 1].first));
    return stops.back().second;
}

// The black over the lower part of a poster that words stand on.
std::shared_ptr<const Image> PosterShade() {
    static const std::shared_ptr<const Image> made = [] {
        constexpr int kHeight = 256;
        constexpr std::array<Stop, 5> kDown{{{0.0, 0.0}, {0.5, 0.0}, {0.64, 0.35}, {0.8, 0.58}, {1.0, 0.7}}};
        Image shade = Image::Make(1, kHeight);
        for (int j = 0; j < kHeight; ++j) shade.rgba[static_cast<std::size_t>(j) * 4 + 3] = static_cast<float>(Along(kDown, (j + 0.5) / kHeight));
        return std::make_shared<const Image>(std::move(shade));
    }();
    return made;
}

// The row that says how much was played: a symbol, the bar while it is partly played, and what is left.
Element StatusRow(const CatalogueModel& model, const std::string& key) {
    constexpr double kBar = 26.0, kThick = 4.0;
    const Seen* const seen = model.SeenOf(key);
    const Watched watched = seen != nullptr ? WatchedOf(*seen) : Watched::No;
    std::vector<Element> row{C::SymbolImage(watched == Watched::Yes ? "checkmark"_symbol : "play.fill"_symbol, 11.0, Symbol::MediumSemiboldScalars, White(kSecondary))};
    if (watched == Watched::Partly)
        row.push_back(ZStack(Runtime::Alignment{Leading, Center},
                             {C::Shape(C::ShapeKind::Capsule, White(0.2f)),
                              C::Shape(C::ShapeKind::Capsule, White(kSecondary)).Frame(std::max(PartPlayed(*seen) * kBar, 1.1 * kThick), kThick)})
                          .Frame(kBar, kThick));
    row.push_back(Line(watched == Watched::Partly ? TimeText(*seen) : LengthText(model.DurationOf(key)), 13.0, White(kSecondary), Weight::Medium));
    return HStack({.spacing = 6.0}, std::move(row));
}

// A card: a film's picture, and lines under it; or a poster, which says its name itself (a film without one has it over its picture). The
// pointer on it draws Lumen's white edge.
struct Card {
    Model model;
    std::string id, path;          // of the title or the video, and of the file its picture is from
    std::string over, name, under; // over and under: empty, none
    bool status = false;
    double width = 0.0;
    std::function<void()> action;
    std::function<void(bool)> hovered;
    std::optional<Seen> seen;      // as it was described, to tell when it is another
    std::string art = {};          // a picture's file in place of the film's own
    bool tall = false;             // a poster
    std::string film = {};         // an add-on's film, by its key: the status is its own
    std::function<void()> versions = {};   // the button over it, while the pointer is there, that shows them
    bool ahead = false;            // it is described before it comes into view
    State<std::shared_ptr<const Still>> still = std::shared_ptr<const Still>();
    State<int> pointed = 0;        // 1: the card, 2: its button
    // Another picture makes it another card: it keeps the one it has.
    std::string Key() const { return id + " " + art; }
    Element body() const {
        std::shared_ptr<const Still> now = *still;
        const double height = std::round(tall ? width / kPoster : width / kRatio);
        if (!now) {
            // A poster in steps of its size on the screen, so that a small one is not a large one reduced.
            constexpr double kStep = 60.0;
            const int across = tall ? static_cast<int>(std::ceil(width * model->scale / kStep) * kStep) : kSmallStill, down = tall ? across * 3 / 2 : across * 9 / 16;
            const auto told = [still = still](std::shared_ptr<const Still> come) { still.Set(std::move(come)); };
            if (!art.empty()) now = model->LookAt(art, across, down, false, told, ahead);
            else if (!path.empty()) now = model->Look(path, across, down, told);
        }
        const bool bare = art.empty() && path.empty();   // nothing to show a picture of
        const std::string key = (tall ? "poster " : "still ") + (art.empty() ? path + std::to_string(seen ? seen->position : 0.0) : art);
        Element picture = now && now->picture ? Shown(now->picture, key, kRadius) : Rounded(kPlaceholder, kRadius);
        if (tall && (art.empty() || (now && !now->picture))) {
            C::ControlOverlay shade;
            shade.picture = PosterShade(), shade.pictureKey = "poster shade", shade.cornerRadius = kRadius, shade.continuous = true;
            picture = std::move(picture)
                          .Overlay(C::Picture(std::move(shade)))
                          .Overlay(C::TextBlock(Words(name, 13.0, kWhite, Weight::Bold), {.limit = 3, .widest = width - 24.0}).Padding(12.0), {Leading, Bottom});
        }
        if (bare || (now && !now->picture)) picture = std::move(picture).Overlay(C::SymbolImage("film"_symbol, 30.0, Symbol::MediumLightScalars, White(0.35f)));
        // Going from the card to its button tells both, in either order.
        const auto tells = [&](int place) {
            return [pointed = pointed, hovered = hovered, place](bool in) {
                if (*pointed == (in ? place : 0) || (!in && *pointed != place)) return;
                if (hovered) hovered(in);
                Runtime::WithAnimation(Runtime::Animation::EaseInOut(0.15), [&] { pointed.Set(in ? place : 0); });
            };
        };
        picture = std::move(picture).Overlay(Rounded(White(0.1f), kRadius, 0.5)).Overlay(Rounded(kWhite, kRadius, 2.0).Opacity(*pointed != 0 ? 1.0 : 0.0)).Overlay(C::TapArea(action, {}, tells(1)));
        if (versions && *pointed != 0)
            picture = std::move(picture).Overlay(C::Shape(C::ShapeKind::Circle, *pointed == 2 ? kWhite : Color{0.0f, 0.0f, 0.0f, 0.6f})
                                                     .Overlay(C::SymbolImage("list.bullet"_symbol, 13.0, Symbol::MediumSemiboldScalars, *pointed == 2 ? kBlack : kWhite))
                                                     .Overlay(C::TapArea(versions, {}, tells(2)))
                                                     .Frame(28.0, 28.0)
                                                     .Padding(8.0),
                                                 {Trailing, Top});
        std::vector<Element> lines{std::move(picture).Frame(width, height)};
        if (tall) return std::move(lines.front());
        const auto line = [&](Element text, double top) { lines.push_back(std::move(text).Padding(Runtime::EdgeInsets{top, 0.0, 0.0, 0.0})); };
        if (!over.empty()) line(Line(over, 11.0, White(kFaded)), 8.0);
        line(Line(name, 15.0, kWhite), over.empty() ? 8.0 : 2.0);
        if (!under.empty()) line(Line(under, 13.0, White(kFaded)), 2.0);
        if (status) line(StatusRow(*model, film.empty() ? path : film), 4.0);
        return VStack({Leading, 0.0}, std::move(lines)).Frame(width, std::nullopt, {Leading, Top});
    }
    bool operator==(const Card& other) const {
        return id == other.id && path == other.path && over == other.over && name == other.name && under == other.under && status == other.status && width == other.width && seen == other.seen && art == other.art && tall == other.tall && film == other.film && ahead == other.ahead && !action == !other.action && !versions == !other.versions;
    }
};

std::string Number(std::size_t count, const char* one, const char* many) { return std::to_string(count) + " " + (count == 1 ? one : many); }

std::string AboutTitle(const Title& title) {
    std::string about = title.year != 0 ? std::to_string(title.year) : std::string();
    if (title.kind == Title::Kind::Show) about += (about.empty() ? "" : " \xC2\xB7 ") + Number(title.videos.size(), "episode", "episodes");
    return about.empty() ? "Film" : about;
}

std::string EpisodeText(const Video& video) {
    std::string text = "Episode " + std::to_string(video.episode);
    if (video.lastEpisode > video.episode) text += "\xE2\x80\x93" + std::to_string(video.lastEpisode);
    return text;
}

std::string SeasonText(int season) { return season == 0 ? "Specials" : "Season " + std::to_string(season); }

std::optional<Seen> SeenCopy(const CatalogueModel& model, const std::string& key) {
    const Seen* const seen = model.SeenOf(key);
    return seen != nullptr ? std::optional<Seen>(*seen) : std::nullopt;
}

// Titles stand as posters where at least half of them have one.
bool Tall(const CatalogueModel& model, Title::Kind kind) {
    std::size_t all = 0, with = 0;
    for (const Title& title : *model.titles)
        if (title.kind == kind) ++all, with += title.poster.empty() ? 0 : 1;
    return with > 0 && with * 2 >= all;
}

Card TitleCard(const Model& model, const Title& title, double width, bool tall) {
    const std::string& path = title.videos[model->NextOf(title)].path;
    return Card{model, title.id, path, {}, title.name, AboutTitle(title), false, width, [model = model.get(), id = title.id] { model->Open(id); }, {}, SeenCopy(*model, path), tall ? title.poster : title.backdrop, tall};
}

// An add-on's title: the person's own, when it is in the folders.
Card ToldCard(const Model& model, const Photon::Meta& meta, double width) {
    const Title told = TitleOf(meta);
    const Title* const own = model->OwnOf(told);
    Card card{model, told.id, {}, {}, told.name, {}, false, width, {}, {}, std::nullopt, told.poster, true};
    if (own != nullptr) card.action = [model = model.get(), id = own->id] { model->Open(id); };
    else card.action = [model = model.get(), meta] { model->OpenTold(meta); };
    return card;
}

std::string KindsOf(const Photon::Listing& listing) { return listing.type == "series" ? "Shows" : "Films"; }

// A shelf: its header, its cards in one row, and the arrows that turn it while the pointer is on it.
struct Shelf {
    Model model;
    std::string id;
    std::string heading;
    std::vector<Card> cards;
    GridStyle style = GridStyle::Wide;
    std::size_t first = 0;                        // the card it opens at
    std::vector<std::pair<std::size_t, std::string>> parts = {};   // where the seasons begin; the heading is the one in view
    std::string note = {};                        // beside the heading, fainter
    std::function<void()> all = {};               // the heading pressed: the whole of it
    State<double> offset = -1.0;                  // -1: where it opens
    State<int> pointed = 0;                       // which of its places the pointer is on

    double Width() const { return PageWidth(*model); }
    double Offset(double card) const {
        // Where it was turned to before it went out of view, when it did.
        const auto before = model->turned.find(id);
        const double place = *offset >= 0.0 ? *offset : before != model->turned.end() ? before->second : -1.0;
        return place >= 0.0 ? std::min(place, ShelfEnd(card, cards.size(), Width())) : std::min(static_cast<double>(first) * (card + kCardGap), ShelfEnd(card, cards.size(), Width()));
    }

    void To(double place) const {
        // Farther than a turn there is nothing described to go past: it is there at once.
        const bool near = std::abs(place - Offset(CardWidth(style, Width()))) <= Width();
        model->turned[id] = place;
        if (near) Runtime::WithAnimation(Runtime::Animation::EaseInOut(0.25), [&] { offset.Set(place); });
        else offset.Set(place);
        model->actions.redraw();
    }
    // Leaving one place for another tells both, in either order.
    std::function<void(bool)> Tells(int place) const {
        return [pointed = pointed, place](bool in) {
            if (!in && *pointed != place) return;
            Runtime::WithAnimation(Runtime::Animation::EaseInOut(0.3), [&] { pointed.Set(in ? place : 0); });
        };
    }
    Element Arrow(bool forward, double card, bool shown) const {
        C::ControlOverlay back;
        back.color = {0.2f, 0.2f, 0.21f, 0.92f}, back.shadows = {{{0.0f, 0.0f, 0.0f, 0.25f}, 12.0, 0.0, 0.0}};
        const auto turn = [shelf = *this, forward, card] {
            if (const double at = shelf.Offset(card); true) shelf.To(TurnShelf(at, forward, card, shelf.cards.size(), shelf.Width()));
        };
        Element arrow = C::Shape(C::ShapeKind::Capsule, back)
                            .Overlay(C::SymbolImage(forward ? "chevron.compact.right"_symbol : "chevron.compact.left"_symbol, 26.0, Symbol::MediumRegularScalars, White(kSecondary)))
                            .Frame(28.0, 52.0)
                            .Opacity(shown ? 1.0 : 0.0);
        return shown ? std::move(arrow).Overlay(C::TapArea(turn, {}, Tells(forward ? 2 : 1))) : std::move(arrow);
    }
    Element Heading(double card) const {
        if (parts.empty()) {
            std::vector<Element> words{Line(heading, 17.0, kWhite, Weight::Bold)};
            if (!note.empty()) words.push_back(Line(note, 13.0, White(kSecondary)));
            if (all) words.push_back(C::SymbolImage("chevron.right"_symbol, 11.0, Symbol::MediumSemiboldScalars, White(kSecondary)));
            Element line = HStack({.spacing = 6.0}, std::move(words));
            return all ? std::move(line).Overlay(C::TapArea(all)) : std::move(line);
        }
        // The season of the first card at least half in view; the last one's once the end is.
        const double at = Offset(card), end = ShelfEnd(card, cards.size(), Width());
        const std::size_t front = end > 0.0 && at >= end ? cards.size() - 1 : static_cast<std::size_t>(std::lround(at / (card + kCardGap)));
        std::size_t part = 0;
        while (part + 1 < parts.size() && parts[part + 1].first <= front) ++part;
        Element name = Line(parts[part].second, 17.0, kWhite, Weight::Bold);
        if (parts.size() < 2) return name;
        const auto open = [shelf = *this, card] {
            C::MenuRequest request;
            for (const auto& [index, title] : shelf.parts) {
                C::MenuItem item;
                item.title = title, item.action = [shelf, card, index] { shelf.To(std::min(static_cast<double>(index) * (card + kCardGap), ShelfEnd(card, shelf.cards.size(), shelf.Width()))); };
                request.items.push_back(std::move(item));
            }
            request.pressed = false;
            shelf.model->actions.menu(std::move(request));
        };
        return HStack({.spacing = 4.0}, std::move(name), C::SymbolImage("chevron.up.chevron.down"_symbol, 13.0, Symbol::MediumMediumScalars, White(kSecondary))).Overlay(C::TapArea(open)).Id("seasons");
    }
    Element body() const {
        if (cards.empty()) return Spacer(0.0);
        const double width = Width(), card = CardWidth(style, width), at = Offset(card), end = ShelfEnd(card, cards.size(), width);
        // Only the cards in view and a turn to either side of it: a season may have two hundred, and each asks for its picture.
        const double step = card + kCardGap;
        const std::size_t from = static_cast<std::size_t>(std::max(0.0, std::floor((at - width) / step)));
        const std::size_t to = std::min(cards.size(), static_cast<std::size_t>(std::ceil((at + 2.0 * width) / step)));
        std::vector<Element> row;
        for (std::size_t i = from; i < to; ++i) {
            const Card& each = cards[i];
            Card placed = each;
            placed.width = card, placed.hovered = Tells(3);
            placed.ahead = static_cast<double>(i + 1) * step <= at || static_cast<double>(i) * step >= at + width;
            row.push_back(Element(std::move(placed)).Id(each.Key()));
        }
        Element shelf = HStack({Top, kCardGap}, std::move(row))
                            .FixedSize(true, false)
                            .Padding(Runtime::EdgeInsets{0.0, kSidebar + kPageMargin, 0.0, 0.0})
                            .Offset(static_cast<double>(from) * step - at, 0.0)
                            .Frame(model->body.width, std::nullopt, {Leading, Top})
                            .Clipped()
                            .Background(C::TapArea({}, {}, Tells(4)));
        const double middle = std::round(card / (cards.front().tall ? kPoster : kRatio)) * 0.5 - 26.0, side = (kPageMargin - 28.0) * 0.5;
        const bool over = *pointed != 0;
        shelf = std::move(shelf)
                    .Overlay(Arrow(false, card, over && at > 0.0).Padding(Runtime::EdgeInsets{middle, kSidebar + side, 0.0, 0.0}), {Leading, Top})
                    .Overlay(Arrow(true, card, over && at < end).Padding(Runtime::EdgeInsets{middle, 0.0, 0.0, side}), {Trailing, Top});
        return VStack({Leading, 0.0}, Heading(card).Padding(Runtime::EdgeInsets{16.0, kSidebar + kPageMargin, 10.0, kPageMargin}), std::move(shelf));
    }
    bool operator==(const Shelf& other) const { return id == other.id && heading == other.heading && cards == other.cards && first == other.first && parts == other.parts && model->body.width == width_ && other.width_ == width_; }
    double width_ = model ? model->body.width : 0.0;
};

// Lumen's own button, white with black content; a film partly played shows how far in it.
struct PlayButton {
    std::string id, title;
    double played = 0.0;
    std::string symbol = "play.fill"_symbol;
    std::function<void()> action;
    State<bool> pressed = false;
    Element body() const {
        std::vector<Element> parts{C::SymbolImage(symbol, 15.0, Symbol::MediumMediumScalars, kBlack)};
        if (played > 0.0)
            parts.push_back(ZStack(Runtime::Alignment{Leading, Center},
                                   {C::Shape(C::ShapeKind::Capsule, Color{0.0f, 0.0f, 0.0f, 0.2f}), C::Shape(C::ShapeKind::Capsule, kBlack).Frame(std::max(50.0 * played, 5.0), 5.0)})
                                .Frame(50.0, 5.0));
        parts.push_back(Line(title, 15.0, kBlack, Weight::Bold));
        Runtime::FlexFrameOptions room;
        room.minWidth = 130.0;
        return HStack({.spacing = 6.0}, std::move(parts))
            .Padding(Runtime::EdgeInsets{0.0, 12.0, 0.0, 12.0})
            .Frame(room)
            .Frame(std::nullopt, 36.0)
            .Background(C::Shape(C::ShapeKind::Capsule, White(*pressed ? 0.75f : 1.0f)))
            .Overlay(C::TapArea(action, [pressed = pressed](bool down) { pressed.Set(down); }));
    }
    bool operator==(const PlayButton& other) const { return id == other.id && title == other.title && played == other.played; }
};

Element RoundButton(const char* symbol, std::function<void()> action) {
    return C::ActionButton("", symbol, std::move(action)).ButtonStyle(GlassStyle).ButtonBorderShape(Circle).ControlSize(ExtraLarge);
}

// The banner's three black gradients as one picture: from the leading edge, up from the bottom, and round the top's trailing part.
std::shared_ptr<const Image> BannerShade() {
    static const std::shared_ptr<const Image> made = [] {
        constexpr int kWidth = 320, kHeight = 180;
        constexpr std::array<Stop, 8> kUp{{{0.0, 0.0}, {0.64, 0.0}, {0.71, 0.03}, {0.78, 0.135}, {0.84, 0.27}, {0.91, 0.405}, {0.95, 0.54}, {1.0, 0.675}}};
        constexpr std::array<Stop, 9> kRound{{{0.0, 0.0}, {0.19, 0.04}, {0.36, 0.15}, {0.51, 0.30}, {0.53, 0.33}, {0.65, 0.49}, {0.77, 0.67}, {0.89, 0.85}, {1.0, 1.0}}};
        Image shade = Image::Make(kWidth, kHeight);
        for (int j = 0; j < kHeight; ++j)
            for (int i = 0; i < kWidth; ++i) {
                const double x = (i + 0.5) / kWidth, y = (j + 0.5) / kHeight;
                constexpr double kX = 0.41, kY = -0.1;
                const double side = 0.14 * (1.0 - std::clamp((x * kX + (y - 0.6) * kY) / (kX * kX + kY * kY), 0.0, 1.0));
                const double round = Along(kRound, std::hypot((x - 0.667) / 1.06, y / 1.884));
                shade.rgba[static_cast<std::size_t>(j * kWidth + i) * 4 + 3] = static_cast<float>(1.0 - (1.0 - side) * (1.0 - Along(kUp, y)) * (1.0 - round));
            }
        return std::make_shared<const Image>(std::move(shade));
    }();
    return made;
}

struct BannerPicture {
    Model model;
    std::string path, art;   // the film's, and a picture's file in place of its own
    State<std::shared_ptr<const Still>> still = std::shared_ptr<const Still>();
    Element body() const {
        std::shared_ptr<const Still> now = *still;
        if (!now) {
            const auto told = [still = still](std::shared_ptr<const Still> come) { Runtime::WithAnimation(Runtime::Animation::EaseInOut(0.2), [&] { still.Set(std::move(come)); }); };
            if (!art.empty()) now = model->LookAt(art, kLargeStill, kLargeStill * 9 / 16, false, told);
            else if (!path.empty()) now = model->Look(path, kLargeStill, kLargeStill * 9 / 16, told);
        }
        if (!now || !now->picture) return C::Shape(C::ShapeKind::Rectangle, kPlaceholder);
        return Shown(now->picture, "banner " + (art.empty() ? path : art));
    }
    bool operator==(const BannerPicture& other) const { return path == other.path && art == other.art; }
};

// A title's name, by its logo when there is one.
struct TitleName {
    Model model;
    std::string name, logo;
    State<std::shared_ptr<const Still>> still = std::shared_ptr<const Still>();
    Element body() const {
        constexpr double kWidth = 255.0, kHeight = 50.0;
        std::shared_ptr<const Still> now = *still;
        if (!now && !logo.empty()) now = model->LookAt(logo, static_cast<int>(kWidth) * 2, static_cast<int>(kHeight) * 2, true, [still = still](std::shared_ptr<const Still> come) { still.Set(std::move(come)); });
        if (!now || !now->picture) return C::TextBlock(Words(name, 22.0, kWhite, Weight::Bold), {.limit = 2, .widest = 280.0});
        return Shown(now->picture, "logo " + logo).Frame(now->picture->width * 0.5, now->picture->height * 0.5);
    }
    bool operator==(const TitleName& other) const { return name == other.name && logo == other.logo; }
};

std::string Joined(const std::vector<std::string>& words, const char* between, std::size_t most = static_cast<std::size_t>(-1)) {
    std::string all;
    for (std::size_t i = 0; i < words.size() && i < most; ++i) all += (i == 0 ? "" : between) + words[i];
    return all;
}

// What is told of a title, in the three columns of the TV app's footer: the story, who made it, and the file.
Element Information(const Model& model, const Title& title, const Video& video) {
    constexpr std::size_t kCast = 12;
    const double wide = std::floor((PageWidth(*model) - 2.0 * kPageMargin - 2.0 * kCardGap) / 3.0);
    std::vector<Element> columns;
    using Row = std::pair<std::string, std::string>;
    const auto column = [&](const char* heading, const std::vector<Row>& rows) {
        std::vector<Element> lines{Line(heading, 15.0, kWhite, Weight::Bold)};
        for (const auto& [label, words] : rows) {
            if (words.empty()) continue;
            std::vector<Element> row;
            if (!label.empty()) row.push_back(Line(label, 11.0, White(kSecondary)));
            for (std::size_t from = 0; from < words.size();) {   // a paragraph for each line
                const std::size_t to = std::min(words.find('\n', from), words.size());
                row.push_back(C::TextBlock(Words(words.substr(from, to - from), 13.0, White(kFaded)), {.widest = wide}));
                from = to + 1;
            }
            lines.push_back(VStack({Leading, 2.0}, std::move(row)));
        }
        if (lines.size() > 1) columns.push_back(VStack({Leading, 10.0}, std::move(lines)).Frame(wide, std::nullopt, {Leading, Top}));
    };
    column("Synopsis", {{"", title.plot}});
    column("Cast & Crew", {{title.directors.size() > 1 ? "Directors" : "Director", Joined(title.directors, "\n")}, {"Cast", Joined(title.cast, "\n", kCast)}});
    const Still* const known = model->KnownOf(video.path);
    const FilmFacts facts = known != nullptr ? known->facts : FilmFacts();
    column("Information", {{"Genre", Joined(title.genres, ", ")},
                           {"Rated", title.certificate},
                           {"Rating", title.rating.empty() ? std::string() : title.rating + " on IMDb"},
                           {"Video", facts.width > 0 ? std::to_string(facts.width) + " \xC3\x97 " + std::to_string(facts.height) + ", " + facts.codec : std::string()},
                           {"Audio", Joined(facts.sounds, "\n")},
                           {"Subtitles", Joined(facts.subtitles, "\n")},
                           {"File", video.path.empty() ? std::string() : Utf8(PathOf(video.path).filename())}});
    return HStack({Top, kCardGap}, std::move(columns)).Padding(Runtime::EdgeInsets{24.0, kSidebar + kPageMargin, 0.0, kPageMargin});
}

void Play(const CatalogueModel& model, const std::string& path, bool fromStart = false) { model.actions.open(PathOf(path), fromStart); }

// "2025-07-14T04:00:00.000Z" as "Jul 14, 2025"; empty when it is no such day.
std::string DayText(const std::string& released) {
    constexpr std::array<const char*, 12> kMonths{"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (released.size() < 10 || released[4] != '-' || released[7] != '-') return {};
    const int month = std::atoi(released.substr(5, 2).c_str()), day = std::atoi(released.substr(8, 2).c_str());
    return month >= 1 && month <= 12 && day >= 1 ? std::string(kMonths[static_cast<std::size_t>(month - 1)]) + " " + std::to_string(day) + ", " + released.substr(0, 4) : std::string();
}

// Under a card of an add-on's film: how its opening goes, else `words`.
std::string ToldNote(const CatalogueModel& model, const std::string& key, std::string words = {}) {
    return model.opening == key ? "Opening\xE2\x80\xA6" : model.refused == key ? "It did not open" : std::move(words);
}

// What an add-on's film played before goes on with: itself, or the episode after it; none when it is over.
std::optional<Photon::Film> GoingOn(const CatalogueModel& model, const Seen& film) {
    const bool show = film.from->type == "series";
    const Watched watched = WatchedOf(film);
    if (watched != Watched::Yes) return show || watched == Watched::Partly ? film.from : std::nullopt;
    const auto after = model.after.find(film.Key());
    if (after == model.after.end()) return std::nullopt;
    const Seen* const seen = model.SeenOf(after->second.Key());
    return seen != nullptr && WatchedOf(*seen) == Watched::Yes ? std::nullopt : std::optional(after->second);
}

Element TitlePage(const Model& model, const Title& title) {
    const double width = PageWidth(*model), height = std::round(width / kRatio);
    const std::size_t next = model->NextOf(title);
    // An add-on's title has no file, and a show of its has no episodes until they are told.
    const Video video = title.videos.empty() ? Video() : title.videos[next];
    const bool here = !video.path.empty();
    const bool offered = !here && model->offered(title);
    const std::string key = KeyOf(title, video);
    const std::optional<Seen> seen = SeenCopy(*model, key);
    const double played = seen ? PartPlayed(*seen) : 0.0;
    const bool show = title.kind == Title::Kind::Show;

    std::string about = title.year != 0 ? std::to_string(title.year) : std::string();
    const auto add = [&](const std::string& text) {
        if (!text.empty()) about += (about.empty() ? "" : " \xC2\xB7 ") + text;
    };
    if (show && !title.videos.empty()) add(Number(Seasons(title).size(), "season", "seasons")), add(Number(title.videos.size(), "episode", "episodes"));
    else if (!show && here) add(LengthText(model->DurationOf(video.path)));
    else if (!show) add(title.runtime);

    add(title.certificate);
    // The file says what it is made of when a picture of it is read; the banner may have another.
    if (here && model->KnownOf(video.path) == nullptr) model->Look(video.path, kSmallStill, kSmallStill * 9 / 16, [](const std::shared_ptr<const Still>&) {});

    std::vector<Element> column{Element(TitleName{model, title.name, title.logo}).Id("name " + title.id + " " + title.logo)};
    const auto below = [&](Element part, double top) { column.push_back(std::move(part).Padding(Runtime::EdgeInsets{top, 0.0, 0.0, 0.0})); };
    if (show && (here || (offered && !title.videos.empty()))) {
        std::string which = (video.season.value_or(1) == 0 ? "Special " : "S" + std::to_string(video.season.value_or(1)) + ", E") + std::to_string(video.episode);
        if (!video.title.empty()) which += " \xC2\xB7 " + video.title;
        below(Line(which, 13.0, White(kFaded)).Frame(280.0, std::nullopt, {Leading, Center}), 8.0);
    }
    if (!title.genres.empty()) below(Line(Joined(title.genres, " \xC2\xB7 ", 3), 13.0, White(kFaded)), 8.0);
    if (const std::string& plot = show && here && !video.plot.empty() ? video.plot : title.plot; !plot.empty()) below(C::TextBlock(Words(plot, 13.0, White(kFaded)), {.limit = 2, .widest = 280.0}), 8.0);
    if (!about.empty()) below(Line(about, 13.0, White(kFaded)), 8.0);
    if (offered) {
        // A show has its episodes only once they are told.
        if (const std::string which = VideoOf(title, video); !show || !title.videos.empty()) {
            const bool opening = !model->opening.empty();
            std::vector<Element> buttons{PlayButton{(opening ? "opening " : "told ") + key, opening ? "Opening\xE2\x80\xA6" : played > 0.0 ? TimeText(*seen) : "Play", opening ? 0.0 : played, opening ? "xmark"_symbol : "play.fill"_symbol,
                                                    [model = model.get(), which, opening] { opening ? model->GiveUp() : model->play(which, false); }}};
            if (!opening && played > 0.0) buttons.push_back(RoundButton("arrow.counterclockwise"_symbol, [model = model.get(), which] { model->play(which, true); }).Id("again " + key));
            if (!opening) buttons.push_back(C::ActionButton("Versions", "", [model = model.get(), which] { model->choose(which); }).ButtonStyle(GlassStyle).ButtonBorderShape(Capsule).ControlSize(ExtraLarge).Id("versions " + key));
            below(HStack({.spacing = 12.0}, std::move(buttons)), 20.0);
            if (!model->refused.empty()) below(C::TextBlock(Words(model->why, 13.0, White(kFaded)), {.limit = 2, .widest = 280.0}), 10.0);
        }
    }
    if (!here && show && title.videos.empty()) {
        // The episodes are what a show is played by: the page says why they are not there.
        using Rest = CatalogueModel::Rest;
        const auto say = [&](const char* words) { below(C::TextBlock(Words(words, 13.0, White(kFaded)), {.widest = 280.0}), 16.0); };
        if (model->toldBy) say("There are no episodes to show yet.");
        else if (model->rest == Rest::Asked) say("Looking for the episodes\xE2\x80\xA6");
        else if (model->rest == Rest::Coming) say("Asking Cinemeta\xE2\x80\xA6");
        else if (model->rest == Rest::Unknown) say("None of your add-ons told of its episodes.");
        else {
            say("Your add-ons do not tell of its episodes. Cinemeta, Stremio\xE2\x80\x99s catalog, does. While it is on, it is also sent the names of the titles in your folders.");
            below(PlayButton{"cinemeta", "Turn On Cinemeta", 0.0, "plus"_symbol, model->actions.useCinemeta}, 12.0);
        }
    } else if (!here && !offered) {
        below(Line("Not in your folders", 13.0, White(kSecondary), Weight::Medium), 20.0);
    } else if (here) {
        std::vector<Element> buttons{PlayButton{video.path, played > 0.0 ? TimeText(*seen) : "Play", played, "play.fill"_symbol, [model = model.get(), path = video.path] { Play(*model, path); }}};
        if (played > 0.0) buttons.push_back(RoundButton("arrow.counterclockwise"_symbol, [model = model.get(), path = video.path] { Play(*model, path, true); }).Id("again " + video.path));
        below(HStack({.spacing = 12.0}, std::move(buttons)), 20.0);
    }

    std::vector<Element> page{ZStack(Runtime::Alignment{Leading, Bottom},
                                     {Element(BannerPicture{model, video.path, title.backdrop}).Id("banner " + title.id + (title.backdrop.empty() ? video.path : title.backdrop)).AspectRatio(kRatio, Runtime::ContentMode::Fill).Frame(model->body.width, height).Clipped(),
                                      Shown(BannerShade(), "banner shade").Frame(width, height).Padding(Runtime::EdgeInsets{0.0, kSidebar, 0.0, 0.0}),
                                      VStack({Leading, 0.0}, std::move(column)).Padding(Runtime::EdgeInsets{0.0, kSidebar + kPageMargin, kPageMargin, 0.0})})
                                  .Frame(model->body.width, height, {Leading, Bottom})};
    if (!title.videos.empty() && (show || title.videos.size() > 1)) {
        Shelf shelf{model, "videos " + title.id, show ? "Episodes" : "Versions", {}, GridStyle::Wide, show ? next : 0};
        for (std::size_t i = 0; i < title.videos.size(); ++i) {
            const Video& each = title.videos[i];
            if (show && (i == 0 || title.videos[i - 1].season != each.season)) shelf.parts.push_back({i, SeasonText(each.season.value_or(1))});
            std::string label = show ? (each.title.empty() ? EpisodeText(each) : each.title) : Utf8(PathOf(each.path).stem());
            if (!here) {
                const std::string film = KeyOf(title, each);
                Card card{model, each.id, {}, (each.season == 0 ? "SPECIAL " : "EPISODE ") + std::to_string(each.episode), std::move(label), ToldNote(*model, film, DayText(each.released)), false, 0.0,
                          offered ? std::function<void()>([model = model.get(), which = each.id] { model->play(which, false); }) : std::function<void()>(), {}, SeenCopy(*model, film), each.still};
                card.film = film, card.status = card.seen && WatchedOf(*card.seen) != Watched::No;
                if (offered) card.versions = [model = model.get(), which = each.id] { model->choose(which); };
                shelf.cards.push_back(std::move(card));
                continue;
            }
            shelf.cards.push_back(Card{model, each.path, each.path, show ? (each.season == 0 ? "SPECIAL " : "EPISODE ") + std::to_string(each.episode) : std::string(), std::move(label), {}, true, 0.0,
                                       [model = model.get(), path = each.path] { Play(*model, path); }, {}, SeenCopy(*model, each.path), each.still});
        }
        page.push_back(Element(std::move(shelf)).Id("shelf " + title.id));
    }
    page.push_back(Information(model, title, video));
    return VStack({Leading, 0.0}, std::move(page)).Padding(Runtime::EdgeInsets{0.0, 0.0, kPageMargin, 0.0});
}

Element HomePage(const Model& model) {
    // Only the shelves in view are described, and ask for their pictures: the add-ons may have many.
    std::vector<Shelf> shelves;
    const auto put = [&](Shelf shelf) {
        if (!shelf.cards.empty()) shelves.push_back(std::move(shelf));
    };
    std::set<std::string> told;   // the add-ons' titles met: a show is there once, by its last episode seen
    Shelf going{model, "going", "Continue Watching", {}};
    for (const Seen& film : model->films) {
        if (going.cards.size() == kShelfMost) break;
        if (film.from) {
            const std::string id = "add-on " + film.from->type + "/" + film.from->title;
            if (!told.insert(id).second) continue;
            const std::optional<Photon::Film> on = GoingOn(*model, film);
            if (!on) continue;
            const std::string key = on->Key();
            Card card{model, id, {}, on->season ? Photon::EpisodeWords(*on->season, on->episode) : std::string(), on->name, ToldNote(*model, key, model->SeenOf(key) == nullptr ? "Next Episode" : ""), true, 0.0,
                      [model = model.get(), on = *on] { model->goOn(on); }, {}, SeenCopy(*model, key), !on->still.empty() ? on->still : !on->backdrop.empty() ? on->backdrop : on->poster};
            card.versions = [model = model.get(), on = *on] { model->chooseOf(on); };
            card.film = key, card.status = card.under.empty();   // one line or the other: the page stays where it is
            going.cards.push_back(std::move(card));
            continue;
        }
        const auto place = model->titleOf.find(film.path);
        if (place == model->titleOf.end()) continue;
        // A show is there once, with the episode it goes on with.
        const Title& title = (*model->titles)[place->second];
        if (std::ranges::any_of(going.cards, [&](const Card& card) { return card.id == title.id; })) continue;
        const Video& on = title.videos[model->NextOf(title)];
        const Seen* const seen = model->SeenOf(on.path);
        const bool show = title.kind == Title::Kind::Show, over = seen != nullptr && WatchedOf(*seen) == Watched::Yes;
        if (over || (!show && WatchedOf(film) != Watched::Partly)) continue;
        going.cards.push_back(Card{model, title.id, on.path, show ? "S" + std::to_string(on.season.value_or(1)) + ", E" + std::to_string(on.episode) : std::string(), title.name, {}, true, 0.0,
                                       [model = model.get(), path = on.path] { Play(*model, path); }, {}, SeenCopy(*model, on.path)});
    }
    put(std::move(going));
    for (const auto& [kind, heading] : {std::pair(Title::Kind::Film, "Films"), std::pair(Title::Kind::Show, "Shows")}) {
        const bool tall = Tall(*model, kind);
        Shelf shelf{model, heading, heading, {}, tall ? GridStyle::Poster : GridStyle::Wide};
        for (const Title& title : *model->titles)
            if (title.kind == kind && shelf.cards.size() < kShelfMost) shelf.cards.push_back(TitleCard(model, title, 0.0, tall));
        put(std::move(shelf));
    }
    for (const std::shared_ptr<const Photon::Listing>& listing : model->listings) {
        Shelf shelf{model, listing->id, listing->name.empty() ? KindsOf(*listing) : listing->name, {}, GridStyle::Poster};
        shelf.note = (listing->name.empty() ? "" : KindsOf(*listing) + " \xC2\xB7 ") + listing->addOn;
        shelf.all = [model = model.get(), id = listing->id] { model->OpenListing(id); };
        for (const Photon::Meta& meta : listing->metas)
            if (shelf.cards.size() < kShelfMost) shelf.cards.push_back(ToldCard(model, meta, 0.0));
        put(std::move(shelf));
    }
    std::vector<Runtime::LazySection> sections(1);
    sections[0].count = shelves.size();
    sections[0].row = [shelves = std::make_shared<const std::vector<Shelf>>(std::move(shelves))](std::size_t i) { return Element((*shelves)[i]).Id("shelf " + (*shelves)[i].id); };
    return Runtime::LazyVStack({Leading, 0.0}, std::move(sections)).Padding(Runtime::EdgeInsets{model->top, 0.0, kPageMargin, 0.0});
}

Element Grid(const Model& model, GridStyle style, Element heading, std::vector<Card> cards) {
    const double width = PageWidth(*model), card = CardWidth(style, width);
    std::vector<Runtime::GridSection> sections(1);
    for (Card& each : cards) {
        std::string id = "cell " + each.Key();
        each.width = card;
        sections[0].cells.push_back(Element(std::move(each)).Id(std::move(id)));
    }
    Runtime::GridItem column;
    column.kind = Runtime::GridItem::Kind::Fixed, column.a = card, column.spacing = kCardGap;
    Runtime::LazyVGridOptions grid;
    grid.columns.assign(ColumnsOf(style, width), column), grid.alignment = Leading, grid.spacing = kCardGap;
    return VStack({Leading, 10.0}, std::move(heading), Runtime::LazyVGrid(std::move(grid), std::move(sections)))
        .Padding(Runtime::EdgeInsets{model->top + 16.0, kSidebar + kPageMargin, kPageMargin, kPageMargin});
}

Element GridPage(const Model& model, Title::Kind kind, const char* heading) {
    const bool tall = Tall(*model, kind);
    std::vector<Card> cards;
    for (const Title& title : *model->titles)
        if (title.kind == kind) cards.push_back(TitleCard(model, title, 0.0, tall));
    return Grid(model, tall ? GridStyle::Poster : GridStyle::Library, Line(cards.empty() ? std::string(heading) + ": none in your folders" : std::string(heading), 17.0, kWhite, Weight::Bold), std::move(cards));
}

// An add-on's catalogue as far as it was read; more is asked for as its end comes near (CatalogueScreen::Update).
Element ListingPage(const Model& model, const Photon::Listing& listing) {
    std::vector<Card> cards;
    for (const Photon::Meta& meta : listing.metas) cards.push_back(ToldCard(model, meta, 0.0));
    const std::string name = listing.name.empty() ? KindsOf(listing) : listing.name, note = (listing.name.empty() ? "" : KindsOf(listing) + " \xC2\xB7 ") + listing.addOn;
    // Beside the button that goes back.
    Element heading = HStack({.spacing = 6.0}, Line(name, 17.0, kWhite, Weight::Bold), Line(note, 13.0, White(kSecondary))).Padding(Runtime::EdgeInsets{0.0, 28.0, 8.0, 0.0});
    return Grid(model, GridStyle::Poster, std::move(heading), std::move(cards));
}

constexpr const char* kSharpKey = "VersionQuality";

std::optional<Photon::Sharpness> KeptSharpness() {
    const std::optional<Glassier::Asset::Value> kept = Platform::Preferences::CopyValue("Lumen", kSharpKey);
    if (!kept || kept->kind != Glassier::Asset::Value::Kind::String) return std::nullopt;
    const auto named = std::ranges::find(Photon::kSharpnesses, kept->text, [](Photon::Sharpness each) { return std::string(Photon::NameOf(each)); });
    return named != Photon::kSharpnesses.end() ? std::optional(*named) : std::nullopt;
}

void KeepSharpness(std::optional<Photon::Sharpness> sharp) {
    Glassier::Asset::Value value;
    value.kind = Glassier::Asset::Value::Kind::String, value.text = sharp ? Photon::NameOf(*sharp) : "All";
    std::string error;
    if (!Platform::Preferences::SetValue("Lumen", kSharpKey, value, &error)) std::fprintf(stderr, "Lumen: the versions' quality was not kept: %s\n", error.c_str());
}

// One kind the versions are narrowed to, or all: the one chosen is white with black words, as Lumen's selections are.
struct KindChip {
    Model model;
    std::optional<Photon::Sharpness> kind;
    bool on = false;
    State<bool> pointed = false;
    Element body() const {
        constexpr double kHeight = 28.0, kSide = 14.0;
        return Line(kind ? Photon::NameOf(*kind) : "All", 13.0, on ? Color{0.0f, 0.0f, 0.0f, 1.0f} : kWhite, Weight::Semibold)
            .Frame(std::nullopt, kHeight)
            .Padding(Runtime::EdgeInsets{0.0, kSide, 0.0, kSide})
            .Background(Rounded(on ? kWhite : White(*pointed ? 0.18f : 0.1f), kHeight * 0.5))
            .Overlay(C::TapArea(
                [model = model.get(), kind = kind] {
                    if (std::exchange(model->sharp, kind) == kind) return;
                    KeepSharpness(kind);
                    if (model->changed) model->changed();
                },
                {},
                [pointed = pointed](bool in) {
                    if (*pointed != in) Runtime::WithAnimation(Runtime::Animation::EaseInOut(0.15), [&] { pointed.Set(in); });
                }));
    }
    bool operator==(const KindChip& other) const { return kind == other.kind && on == other.on; }
};

// One of a film's versions: how sharp it is, what its add-on says of it and how large it is.
struct VersionRow {
    Model model;
    Photon::Stream stream;
    double width = 0.0;
    std::string note = {};      // under the size
    std::string refused = {};   // why it did not open
    bool opening = false;
    State<bool> pointed = false;
    Element body() const {
        constexpr double kQuality = 104.0, kSize = 104.0, kSide = 16.0, kGap = 16.0;
        const Photon::Version version = Photon::VersionOf(stream);
        const double middle = std::max(1.0, width - 2.0 * (kSide + kGap) - kQuality - kSize);
        const auto small = [](const std::string& words, float opacity) { return Line(words, 11.0, White(opacity)); };
        std::vector<Element> sharp{Line(version.quality.empty() ? "\xE2\x80\x94" : version.quality, 17.0, version.quality.empty() ? White(kSecondary) : kWhite, Weight::Bold)};
        if (!version.range.empty()) sharp.push_back(small(version.range, kFaded));
        std::vector<Element> told{C::TextBlock(Words(version.title, 13.0, kWhite, Weight::Semibold), {.limit = 2, .widest = middle})};
        for (const std::string& words : {version.about, version.name})
            if (!words.empty()) told.push_back(C::TextBlock(Words(words, 11.0, White(kSecondary)), {.limit = 2, .widest = middle}));
        if (!refused.empty()) told.push_back(C::TextBlock(Words(refused, 13.0, kWhite), {.widest = middle}));
        std::vector<Element> side;
        if (!version.size.empty()) side.push_back(Line(version.size, 13.0, kWhite, Weight::Medium));
        if (const std::string words = opening ? "Opening\xE2\x80\xA6" : note; !words.empty()) side.push_back(small(words, kFaded));
        return HStack({.spacing = kGap}, VStack({Leading, 2.0}, std::move(sharp)).Frame(kQuality, std::nullopt, {Leading, Center}), VStack({Leading, 3.0}, std::move(told)).Frame(middle, std::nullopt, {Leading, Center}),
                      VStack({Trailing, 2.0}, std::move(side)).Frame(kSize, std::nullopt, {Trailing, Center}))
            .Padding(Runtime::EdgeInsets{10.0, kSide, 10.0, kSide})
            .Background(Rounded(White(*pointed ? 0.14f : 0.07f), kRadius))
            .Overlay(C::TapArea([model = model.get(), stream = stream, opening = opening] { opening ? model->GiveUp() : model->playVersion(stream); }, {},
                                [pointed = pointed](bool in) {
                                    if (*pointed != in) Runtime::WithAnimation(Runtime::Animation::EaseInOut(0.15), [&] { pointed.Set(in); });
                                }));
    }
    bool operator==(const VersionRow& other) const { return stream == other.stream && width == other.width && note == other.note && refused == other.refused && opening == other.opening; }
};

// The versions of a film, by add-on; the one it was last played from before them.
Element VersionsPage(const Model& model) {
    constexpr double kApart = 8.0;
    const Photon::StreamList& list = *model->versions;
    const Photon::Film& film = model->choosing->film;
    const std::string key = film.Key();
    const Seen* const seen = model->SeenOf(key);
    const std::string file = seen != nullptr && seen->from ? seen->from->file : std::string();
    const double width = PageWidth(*model) - 2.0 * kPageMargin;
    struct Group {
        std::string name;
        std::vector<VersionRow> rows;
    };
    std::vector<Photon::Sharpness> kinds = Photon::SharpnessesOf(list.groups);
    // While some add-on is still to answer, the kind chosen may come yet: the others are not shown for a moment in its place.
    if (model->sharp && list.asking && !std::ranges::contains(kinds, *model->sharp)) kinds.insert(std::ranges::upper_bound(kinds, *model->sharp), *model->sharp);
    const std::optional<Photon::Sharpness> only = model->sharp && std::ranges::contains(kinds, *model->sharp) ? model->sharp : std::nullopt;
    auto groups = std::make_shared<std::vector<Group>>();
    std::size_t count = 0, shown = 0;
    bool found = false;
    for (const Photon::StreamGroup& each : list.groups) {
        Group group{each.addOn, {}};
        for (std::size_t i = 0; i < each.streams.size(); ++i) {
            const Photon::Stream& stream = each.streams[i];
            ++count;
            if (only && each.sharp[i] != *only) continue;
            const bool chosen = !model->chosen.empty() && stream.address == model->chosen;
            VersionRow row{model, stream, width, {}, chosen && model->refused == key ? model->why : std::string(), chosen && model->opening == key};
            ++shown;
            if (!found && !file.empty() && Photon::FileOf(stream) == file) {
                found = true, row.note = each.addOn;
                groups->insert(groups->begin(), Group{"Last Played", {std::move(row)}});
            } else {
                group.rows.push_back(std::move(row));
            }
        }
        if (!group.rows.empty()) groups->push_back(std::move(group));
    }
    std::vector<Element> heading{Line(film.Words(), 17.0, kWhite, Weight::Bold)};
    if (count > 0) heading.push_back(Line(list.asking ? "Asking your add-ons\xE2\x80\xA6" : (shown < count ? std::to_string(shown) + " of " : "") + Number(count, "version", "versions"), 13.0, White(kSecondary)));
    // Beside the button that goes back.
    std::vector<Element> page{HStack({.spacing = 6.0}, std::move(heading)).Padding(Runtime::EdgeInsets{0.0, 28.0, 0.0, 0.0})};
    if (kinds.size() > 1 && count > 0) {
        std::vector<Element> chips{Element(KindChip{model, std::nullopt, !only}).Id("kind all")};
        for (const Photon::Sharpness each : kinds) chips.push_back(Element(KindChip{model, each, only == each}).Id(std::string("kind ") + Photon::NameOf(each)));
        page.push_back(HStack({.spacing = 8.0}, std::move(chips)).Padding(Runtime::EdgeInsets{12.0, 0.0, 4.0, 0.0}));
    }
    if (shown == 0) {
        page.push_back(Line(list.asking ? "Asking your add-ons\xE2\x80\xA6" : list.why, 17.0, White(kSecondary), Weight::Bold).Frame(width, std::max(1.0, model->body.height - 2.0 * (model->top + 48.0))));
    } else {
        std::vector<Runtime::LazySection> sections(groups->size());
        for (std::size_t i = 0; i < groups->size(); ++i) {
            const Group& group = (*groups)[i];
            if (!group.name.empty()) sections[i].header = Line(group.name, 15.0, kWhite, Weight::Bold).Padding(Runtime::EdgeInsets{12.0, 0.0, 2.0, 0.0});
            sections[i].count = group.rows.size();
            sections[i].row = [groups, i](std::size_t j) { return Element((*groups)[i].rows[j]).Id("version " + (*groups)[i].name + " " + std::to_string(i) + " " + std::to_string(j)); };
        }
        page.push_back(Runtime::LazyVStack({.alignment = Leading, .spacing = kApart}, std::move(sections)));
    }
    std::string left = list.silent.empty() ? std::string() : Joined(list.silent, ", ") + " did not answer.";
    if (count > 0 && list.torrents > 0) left += (left.empty() ? "" : " ") + Number(list.torrents, "torrent is", "torrents are") + " left out: Settings, Add-ons turns them on.";
    if (!left.empty()) page.push_back(C::TextBlock(Words(left, 13.0, White(kSecondary)), {.widest = width}).Padding(Runtime::EdgeInsets{16.0, 0.0, 0.0, 0.0}));
    return VStack({Leading, 4.0}, std::move(page)).Padding(Runtime::EdgeInsets{model->top + 16.0, kSidebar + kPageMargin, kPageMargin, kPageMargin});
}

constexpr double kSearchField = 36.0, kSearchTop = 8.0;

Element SearchBar(const Model& model) {
    std::vector<Element> bar{C::EditedSearchField("Films and Shows", model->words, [model = model.get()](std::string typed) { model->SearchFor(std::move(typed)); }).Frame(C::SearchToolbarItemMaxWidth, kSearchField).Id("search")};
    if (!model->silent.empty()) bar.push_back(Line(Joined(model->silent, ", ") + " did not answer.", 13.0, White(kSecondary)));
    return HStack({.spacing = 12.0}, std::move(bar)).Padding(Runtime::EdgeInsets{model->top + kSearchTop, kSidebar + kPageMargin, 0.0, kPageMargin}).Id("search bar");
}

Element NothingFound(const Model& model) {
    const bool typed = model->words.find_first_not_of(' ') != std::string::npos;
    Element nothing = !typed             ? Element(C::ContentUnavailableView{"Search", "magnifyingglass"_symbol, "Films and shows in your folders and from your add-ons."})
                      : model->searching ? Line("Searching\xE2\x80\xA6", 17.0, White(kSecondary), Weight::Bold)
                                         : Element(C::ContentUnavailableView::Search(model->words));
    return std::move(nothing).Frame(PageWidth(*model), model->body.height - model->top - kSearchTop - kSearchField).Padding(Runtime::EdgeInsets{0.0, kSidebar, 0.0, 0.0});
}

// What the words find: the person's own titles, then a shelf for each catalogue that has some.
Element FoundPage(const Model& model) {
    const std::vector<const Title*> own = FindTitles(*model->titles, model->words);
    std::vector<Element> shelves{SearchBar(model)};
    if (!own.empty()) {
        const bool tall = std::ranges::count_if(own, [](const Title* title) { return !title->poster.empty(); }) * 2 >= static_cast<std::ptrdiff_t>(own.size());
        Shelf shelf{model, "own", "In Your Folders", {}, tall ? GridStyle::Poster : GridStyle::Wide};
        // The same titles are the same shelf, whatever was typed to find them.
        for (const Title* title : own) shelf.cards.push_back(TitleCard(model, *title, 0.0, tall)), shelf.id += " " + title->id;
        std::string id = shelf.id;
        shelves.push_back(Element(std::move(shelf)).Id(std::move(id)));
    }
    for (const std::shared_ptr<const Photon::Listing>& listing : model->found) {
        Shelf shelf{model, listing->id, KindsOf(*listing), {}, GridStyle::Poster};
        shelf.note = listing->addOn;
        for (const Photon::Meta& meta : listing->metas) shelf.cards.push_back(ToldCard(model, meta, 0.0));
        shelves.push_back(Element(std::move(shelf)).Id(listing->id));
    }
    if (shelves.size() == 1) shelves.push_back(NothingFound(model));
    return VStack({Leading, 0.0}, std::move(shelves)).Padding(Runtime::EdgeInsets{0.0, 0.0, own.empty() && model->found.empty() ? 0.0 : kPageMargin, 0.0});
}

Element EmptyPage(const Model& model) {
    std::vector<Element> words{Line(model->reading ? "Reading your folders\xE2\x80\xA6" : "No films yet", 22.0, kWhite, Weight::Bold)};
    if (!model->reading) {
        words.push_back(Line("Choose a folder with your films and shows.", 13.0, White(kSecondary)));
        words.push_back(Element(PlayButton{"add", "Add Folder\xE2\x80\xA6", 0.0, "folder.badge.plus"_symbol, model->actions.addFolder}).Padding(Runtime::EdgeInsets{12.0, 0.0, 0.0, 0.0}));
    }
    return VStack({Center, 8.0}, std::move(words)).Frame(PageWidth(*model), model->body.height).Padding(Runtime::EdgeInsets{0.0, kSidebar, 0.0, 0.0});
}

struct PageView {
    Model model;
    State<int> revision = 0;
    Element body() const {
        model->changed = [revision = revision] { revision.Set(*revision + 1); };
        (void)*revision;
        const Title* const title = model->Shown();
        std::vector<Element> layers{C::Shape(C::ShapeKind::Rectangle, kGround)};
        const Photon::Listing* const listing = model->ListingShown();
        const bool searches = model->Searches();
        if (model->choosing) {
            const std::string page = "versions " + model->choosing->film.Key();
            layers.push_back(Element(C::ScrollContainer{{.model = model->ScrollOf(page)}, VersionsPage(model)}).Id("page " + page));
        } else if (!searches && title == nullptr && model->titles->empty() && model->listings.empty() && std::ranges::none_of(model->films, [](const Seen& film) { return film.from.has_value(); })) {
            layers.push_back(EmptyPage(model));
        } else {
            const std::string page = title != nullptr ? title->id : listing != nullptr ? listing->id : std::to_string(static_cast<int>(model->section));
            Element content = title != nullptr                     ? TitlePage(model, *title)
                              : listing != nullptr                 ? ListingPage(model, *listing)
                              : searches                           ? FoundPage(model)
                              : model->section == Section::Films ? GridPage(model, Title::Kind::Film, "Films")
                              : model->section == Section::Shows ? GridPage(model, Title::Kind::Show, "Shows")
                                                                 : HomePage(model);
            layers.push_back(Element(C::ScrollContainer{{.model = model->ScrollOf(page)}, std::move(content)}).Id("page " + page));
        }
        if (title != nullptr || listing != nullptr || model->choosing)
            layers.push_back(RoundButton("chevron.backward"_symbol, [model = model.get()] { model->Back(); }).Padding(Runtime::EdgeInsets{model->top + 8.0, kSidebar + 16.0, 0.0, 0.0}).Id("back"));
        return ZStack(Runtime::Alignment{Leading, Top}, std::move(layers)).Frame(model->body.width, model->body.height, {Leading, Top});
    }
    bool operator==(const PageView& other) const { return model == other.model; }
};

struct SidebarView {
    Model model;
    State<int> revision = 0;
    Element body() const {
        model->sidebarChanged = [revision = revision] { revision.Set(*revision + 1); };
        (void)*revision;
        C::SidebarListView list;
        const auto icon = [](const char* symbol) { return C::SymbolImage(symbol, 15.0, Symbol::MediumRegularScalars, kWhite); };
        list.rows = {{"3", "Search", icon("magnifyingglass"_symbol)}, {"0", "Home", icon("house"_symbol)}, {"1", "Films", icon("film"_symbol)}, {"2", "Shows", icon("tv"_symbol)}, {"add", "Add Folder\xE2\x80\xA6", icon("folder.badge.plus"_symbol)}};
        list.selection = std::to_string(static_cast<int>(model->section));
        list.select = [model = model.get()](const std::string& id) {
            if (id == "add") model->actions.addFolder();
            else model->Go(static_cast<Section>(id[0] - '0'));
        };
        return Element(std::move(list)).Padding(Runtime::EdgeInsets{model->top + 16.0, 0.0, 0.0, 0.0}).Frame(kSidebar, model->body.height, {Leading, Top});
    }
    bool operator==(const SidebarView& other) const { return model == other.model; }
};

// How far the add-ons are with a title told by its catalogue alone.
CatalogueModel::Rest RestOf(const Photon::AddOns& addOns, const Photon::Catalogues& catalogues, const std::string& type, const std::string& id) {
    using Rest = CatalogueModel::Rest;
    for (const Photon::Row& row : addOns.Rows())
        if (row.kept.BuiltIn()) {
            // Turned on, it says who it is before it is asked.
            if (row.kept.on && row.kept.addon.json.empty() && row.health != Photon::Health::Failing) return Rest::Coming;
            if (!catalogues.Unknown(type, id)) return Rest::Asked;
            return !row.kept.on && id.starts_with("tt") ? Rest::Off : Rest::Unknown;
        }
    return catalogues.Unknown(type, id) ? Rest::Unknown : Rest::Asked;
}

} // namespace

CatalogueScreen::CatalogueScreen(std::filesystem::path assets, const Photon::AddOns& addOns, Actions actions)
    : assets_(std::move(assets)), actions_(std::move(actions)), model_(std::make_shared<CatalogueModel>()), addOns_(addOns), stills_(std::make_unique<Stills>(actions_.redraw)), fetched_(std::make_unique<Stills>(actions_.redraw, kFetchedAtOnce)), catalogues_(actions_.redraw), search_(actions_.redraw), streams_(actions_.redraw), folders_(actions_.redraw) {
    model_->actions = actions_, model_->stills = stills_.get(), model_->fetched = fetched_.get();
    model_->offered = [this](const Title& title) {
        const auto [type, id] = ToldOf(title.id);
        return !id.empty() && Photon::Offers(addOns_.Active(), type, id);
    };
    model_->sharp = KeptSharpness();
    model_->play = [this](const std::string& video, bool fromStart) { PlayTold(video, fromStart); };
    model_->goOn = [this](Photon::Film film) { Open({std::move(film)}); };
    model_->choose = [this](const std::string& video) {
        if (std::optional<Photon::Wanted> wanted = WantedOf(video)) Choose(std::move(*wanted));
    };
    model_->chooseOf = [this](Photon::Film film) { Choose({std::move(film)}); };
    model_->playVersion = [this](const Photon::Stream& stream) { PlayVersion(stream); };
    model_->find = [this] { Find(); };
    model_->look = [this](const std::string& type, const std::string& id) { catalogues_.Look(type, id); };
    // Only Cinemeta is told the names of the person's files, while it is on (the pane says so).
    folders_.Complete([this](std::vector<Title>& titles, std::stop_token stop, const std::function<void(const std::vector<Title>&)>& publish) {
        const std::vector<Photon::Addon> active = addOns_.Active();
        if (const auto cinemeta = std::ranges::find(active, Photon::kCinemeta, &Photon::Addon::address); cinemeta != active.end()) Complete(titles, *cinemeta, stop, publish);
    });
    // The menu of the seasons opens under their name.
    model_->actions.menu = [this](Components::MenuRequest request) {
        const std::map<std::string, Rect> frames = page_->Frames();
        if (const auto name = frames.find("seasons"); name != frames.end()) request.at = {name->second.x, name->second.y + name->second.height + 4.0};
        actions_.menu(std::move(request));
    };
    page_ = std::make_unique<Components::HostingView>(PageView{model_});
    sidebar_ = std::make_unique<Components::HostingView>(SidebarView{model_});
}

CatalogueScreen::~CatalogueScreen() = default;

void CatalogueScreen::Show(std::vector<Seen> films) {
    model_->films = std::move(films), model_->Index();
    LookNext();
    // The addresses of the versions listed before a film was played may have expired.
    if (model_->choosing) streams_.Ask(addOns_.Active(), *model_->choosing);
    if (model_->changed) model_->changed();
}

void CatalogueScreen::SetTitleBar(double height) {
    if (std::exchange(model_->top, height) == height) return;
    if (model_->changed) model_->changed();
    if (model_->sidebarChanged) model_->sidebarChanged();
}

void CatalogueScreen::Find() {
    const std::size_t from = model_->words.find_first_not_of(' ');
    search_.Ask(addOns_.Active(), from == std::string::npos ? std::string() : model_->words.substr(from, model_->words.find_last_not_of(' ') - from + 1));
}

void CatalogueScreen::Read() {
    const std::uint64_t before = std::exchange(revision_, addOns_.Revision());
    if (before != revision_ && !model_->words.empty()) Find();
    catalogues_.Ask(addOns_.Active());
    LookNext();
    if (model_->told && !model_->toldBy)
        if (const auto [type, id] = ToldOf(model_->told->id); !id.empty()) catalogues_.Look(type, id);
    folders_.Read();
}

void CatalogueScreen::LookNext() {
    ended_.clear();
    std::set<std::string> shows;
    for (const Seen& film : model_->films) {
        if (shows.size() == kShelfMost) break;
        if (!film.from || film.from->type != "series" || !shows.insert(film.from->title).second) continue;
        if (WatchedOf(film) != Watched::Yes || model_->after.contains(film.Key())) continue;
        ended_.push_back(*film.from);
        catalogues_.Look(film.from->type, film.from->title);
    }
}

std::optional<Photon::Wanted> CatalogueScreen::WantedOf(const std::string& video) const {
    if (!model_->told) return std::nullopt;
    const Title& title = *model_->told;
    const auto [type, id] = ToldOf(title.id);
    Photon::Wanted wanted{{type, id, video}};
    Photon::Film& film = wanted.film;
    film.name = title.name, film.poster = title.poster, film.backdrop = title.backdrop;
    if (const auto at = std::ranges::find(title.videos, video, &Video::id); at != title.videos.end()) film.season = at->season, film.episode = at->episode, film.still = at->still;
    // What is told of a title may say where it is, and which of its videos is the film.
    if (const std::shared_ptr<const Photon::Meta> meta = catalogues_.Looked(type, id)) {
        if (video == id) film.video = Photon::VideoToPlay(*meta).value_or(id);
        if (const auto at = std::ranges::find(meta->videos, film.video, &Photon::Video::id); at != meta->videos.end()) wanted.streams = at->streams, film.within = !at->streams.empty();
    }
    return wanted;
}

void CatalogueScreen::PlayTold(const std::string& video, bool fromStart) {
    std::optional<Photon::Wanted> wanted = WantedOf(video);
    if (!wanted) return;
    wanted->fromStart = fromStart;
    Open(std::move(*wanted));
}

void CatalogueScreen::Choose(Photon::Wanted wanted) {
    model_->GiveUp();
    model_->ScrollOf("versions " + wanted.film.Key())->SetOffset(0.0);
    streams_.Ask(addOns_.Active(), wanted);
    model_->versions = streams_.Read();
    model_->choosing = std::move(wanted);
    if (model_->changed) model_->changed();
    actions_.redraw();
}

void CatalogueScreen::PlayVersion(const Photon::Stream& stream) {
    if (!model_->choosing) return;
    model_->GiveUp();
    Photon::Wanted wanted = *model_->choosing;
    wanted.streams = {stream};
    Open(std::move(wanted));
    model_->chosen = stream.address;
}

void CatalogueScreen::Open(Photon::Wanted wanted) {
    const std::string key = wanted.film.Key();
    if (model_->opening == key) return;
    model_->opening = key, model_->refused.clear(), model_->chosen.clear();
    actions_.openTold(std::move(wanted));
    if (model_->changed) model_->changed();
    actions_.redraw();
}

void CatalogueScreen::GiveUp() { model_->GiveUp(); }

void CatalogueScreen::Refused(std::string why) {
    const std::string which = std::exchange(model_->opening, {});
    if (which.empty()) return;
    if (!why.empty()) model_->refused = which, model_->why = std::move(why);
    if (model_->changed) model_->changed();
}

void CatalogueScreen::DeliverAddOns() {
    // The list changed while the library is open: another add-on may be on, or know what the files lack.
    bool changed = revision_ != 0 && addOns_.Revision() != revision_;
    if (changed) {
        Read();
        if (model_->choosing) streams_.Ask(addOns_.Active(), *model_->choosing);
    }
    if (std::shared_ptr<const Photon::StreamList> versions = streams_.Read(); versions != model_->versions) model_->versions = std::move(versions), changed = changed || model_->choosing;
    if (Photon::Listings listings = catalogues_.Read(); listings != model_->listings) model_->listings = std::move(listings), changed = true;
    if (Photon::Listings found = search_.Read(); found != model_->found) model_->found = std::move(found), changed = true;
    if (const bool searching = search_.Asking(); std::exchange(model_->searching, searching) != searching) changed = true;
    if (std::vector<std::string> silent = search_.Silent(); silent != model_->silent) model_->silent = std::move(silent), changed = true;
    std::erase_if(ended_, [&](const Photon::Film& last) {
        const std::shared_ptr<const Photon::Meta> meta = catalogues_.Looked(last.type, last.title);
        if (!meta) return false;
        if (std::optional<Photon::Film> film = Photon::FilmAfter(last, *meta, Photon::NowText())) model_->after.insert_or_assign(last.Key(), std::move(*film)), changed = true;
        return true;
    });
    // More is told of the title shown than its catalogue did.
    if (model_->told && !model_->toldBy && model_->told->id == model_->title) {
        const auto [type, id] = ToldOf(model_->title);
        if ((model_->toldBy = catalogues_.Looked(type, id))) model_->told = std::make_shared<const Title>(Whole(*model_->told, *model_->toldBy)), changed = true;
        else if (const CatalogueModel::Rest rest = RestOf(addOns_, catalogues_, type, id); std::exchange(model_->rest, rest) != rest) changed = true;
    }
    if (changed && model_->changed) model_->changed();
    // The next page once less than two windows of this one are left.
    if (const Photon::Listing* const listing = model_->ListingShown(); listing != nullptr && model_->title.empty() && !model_->choosing && !listing->ended) {
        const double width = PageWidth(*model_), card = std::round(CardWidth(GridStyle::Poster, width) / kPoster) + kCardGap;
        const std::size_t columns = ColumnsOf(GridStyle::Poster, width), rows = (listing->metas.size() + columns - 1) / columns;
        if (static_cast<double>(rows) * card - model_->ScrollOf(listing->id)->Offset() < 3.0 * model_->body.height) catalogues_.More(listing->id);
    }
}

// What the threads have ready: the titles, and the pictures to the cards that wait for them.
void CatalogueScreen::Deliver() {
    DeliverAddOns();
    const std::shared_ptr<const std::vector<Title>> titles = folders_.Titles();
    const bool reading = folders_.Reading();
    if (titles != model_->titles || reading != model_->reading) {
        model_->titles = titles, model_->reading = reading, model_->Index();
        if (model_->changed) model_->changed();
    }
    std::vector<CatalogueModel::Waiting> waiting = std::exchange(model_->waiting, {});
    bool facts = false;
    for (CatalogueModel::Waiting& one : waiting) {
        std::shared_ptr<const Still> still = one.from->Find(one.key);
        if (!still) {
            model_->waiting.push_back(std::move(one));
            continue;
        }
        if (!one.path.empty() && !model_->known.contains(one.path)) {
            auto read = std::make_shared<Still>(*still);
            read->picture = read->glow = nullptr;
            model_->known.emplace(one.path, std::move(read)), facts = true;
        }
        one.told(std::move(still));
        model_->kept.emplace_back(one.from, one.key);
    }
    if (facts && !model_->title.empty() && model_->changed) model_->changed();
    // A card keeps its own picture; what no card shows goes.
    for (; model_->kept.size() > kStillsKept; model_->kept.pop_front()) model_->kept.front().first->Forget(model_->kept.front().second);
}

bool CatalogueScreen::Update(const Stage& stage, std::vector<Render::Layer*>& order, std::string* error) {
    const auto font = Asset::SystemFont(assets_);
    if (!measure_) measure_ = Components::MakeSystemLabelMeasure(font, error, assets_);
    if (!measure_) return false;
    if (!made_) {
        for (Components::HostingView* const view : {page_.get(), sidebar_.get()})
            if (!view->PrepareLayers(stage.renderer.Context(), font, assets_, error)) return false;
        glass_ = std::make_unique<Components::ControlLayers>();
        if (!glass_->SetFonts(stage.renderer.Context(), font, assets_, error)) return false;
        made_ = true;
    }
    if (model_->body.width != stage.body.width || model_->body.height != stage.body.height) {
        model_->body = stage.body;
        if (model_->changed) model_->changed();
        if (model_->sidebarChanged) model_->sidebarChanged();
    }
    Deliver();
    for (Components::HostingView* const view : {page_.get(), sidebar_.get()}) {
        Components::HostingEnvironment environment{Appearance::Dark, true, stage.scale, measure_, App::SystemClipboard()};
        environment.accent = kWhite;
        view->Layout(stage.body, environment);
        if (view == page_.get() && std::exchange(model_->focusSearch, false)) page_->Input().FocusText();
        view->UpdateLayers(stage.renderer.Layers(), stage.body, stage.scale, stage.now);
    }
    model_->AskStills();
    // The sidebar's glass over the page, its corners square as System Settings' is.
    Components::GlassShape shape;
    shape.configuration.Variant = Material::Recipe::GlassVariant::Sidebar;
    shape.configuration.Appearance = Material::Recipe::GlassAppearance::Dark;
    shape.configuration.Width = kSidebar, shape.configuration.Height = stage.body.height;
    Material::SdfEffect::FixedRoundedRect square;
    square.width = kSidebar, square.height = stage.body.height, square.cornerWidth = 0.0, square.cornerHeight = 0.0, square.kind = 0, square.style = 1;
    const auto corners = Material::SdfEffect::CopyRenderLayerCorners(Material::SdfEffect::SetRoundedCorners(square));
    shape.configuration.CornerRadius = corners.cornerRadius, shape.configuration.CornerCurve = corners.cornerCurve;
    shape.scale = stage.scale;
    const Components::ControlGlass glass{shape, std::nullopt, {}};
    glass_->Update(stage.renderer.Layers(), {}, std::span(&glass, 1), stage.body, stage.scale);
    order.insert(order.end(), {&page_->Root(), &glass_->Root(), &sidebar_->Root()});
    return true;
}

void CatalogueScreen::Release() { page_->ReleaseLayers(), sidebar_->ReleaseLayers(), glass_.reset(), made_ = false; }

bool CatalogueScreen::Pointer(Runtime::PointerPhase phase, const Platform::PointerEvent& event) {
    const bool sidebar = sidebar_->OnPointer(phase, event.position, event.clicks, event.modifiers);
    // What lies under the sidebar is not pressed through it.
    if (event.position.x < kSidebar && phase == Runtime::PointerPhase::Down) return sidebar;
    return page_->OnPointer(phase, event.position, event.clicks, event.modifiers) || sidebar;
}

void CatalogueScreen::Scroll(const Platform::ScrollEvent& event) {
    if (event.position.x >= kSidebar) page_->OnScroll(event, Now());
}

void CatalogueScreen::Text(const std::string& utf8) {
    if (!model_->Searches()) return;
    if (!page_->Input().FocusTakesText()) page_->Input().FocusText();
    page_->Input().Text(utf8);
}

bool CatalogueScreen::OverText(Point point) const { return model_->Searches() && page_->Input().OverText(point); }

bool CatalogueScreen::Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    if (key == Runtime::Key::F && modifiers.control) {
        if (phase == Runtime::KeyPhase::Down) model_->Go(Section::Search);
        return true;
    }
    if (model_->Searches()) return page_->OnKey(key, phase, modifiers);
    const Title* const title = model_->Shown();
    if (phase == Runtime::KeyPhase::Up || (title == nullptr && model_->ListingShown() == nullptr && !model_->choosing)) return false;
    if (key == Runtime::Key::Escape || key == Runtime::Key::Backspace) return model_->Back(), true;
    if (title == nullptr || model_->choosing || (key != Runtime::Key::Return && key != Runtime::Key::Space)) return false;
    const Video video = title->videos.empty() ? Video() : title->videos[model_->NextOf(*title)];
    if (!video.path.empty()) return Play(*model_, video.path), true;
    if (!model_->offered(*title) || (title->kind == Title::Kind::Show && title->videos.empty())) return false;
    return PlayTold(VideoOf(*title, video)), true;
}

bool CatalogueScreen::Moving() const { return page_->NeedsFrame() || sidebar_->NeedsFrame(); }

std::optional<double> CatalogueScreen::Wake() const { return page_->NextBlink(); }

} // namespace Lumen

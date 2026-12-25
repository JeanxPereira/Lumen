// The add-ons' catalogues, what is kept of them, and the person's titles told of by an add-on.
#include "Catalogue/Told.h"
#include "Photon/Catalogues.h"
#include "Photon/Kept.h"
#include "Photon/Search.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace Lumen;
using namespace std::chrono_literals;

namespace {

Photon::Meta Made(const char* id, const char* name, const char* year) {
    Photon::Meta meta;
    meta.id = id, meta.type = "movie", meta.name = name, meta.releaseInfo = year;
    return meta;
}

Title Named(const char* name, int year) {
    Title title;
    title.name = name, title.year = year, title.videos.push_back({"C:/a.mkv", std::nullopt, 0, 0, ""});
    return title;
}

} // namespace

TEST_SUITE_BEGIN("told");

TEST_CASE("told: a file's title among a search's results") {
    const std::vector<Photon::Meta> dunes {Made("tt1", "Dune", "2021"), Made("tt2", "Dune: Part Two", "2024"), Made("tt3", "Dune", "1984")};
    CHECK(Match(Named("Dune", 1984), dunes) == 2u);
    CHECK(Match(Named("dune", 1985), dunes) == 2u);   // the year beside it
    CHECK(Match(Named("Dune", 0), dunes) == 0u);      // the likeliest of that name
    CHECK(Match(Named("Dune", 2003), dunes) == std::nullopt);
    // By its name in another language: only the very year tells.
    const std::vector<Photon::Meta> squads {Made("tt4", "Elite Squad", "2007"), Made("tt5", "Elite Squad 2", "2010"), Made("tt6", "Other", "2011")};
    CHECK(Match(Named("Tropa de Elite", 2007), squads) == 0u);
    CHECK(Match(Named("Tropa de Elite 2", 2010), squads) == 1u);
    CHECK(Match(Named("Tropa de Elite", 2011), squads) == std::nullopt);
    CHECK(Match(Named("Tropa de Elite", 0), squads) == std::nullopt);
    // A result without a year comes after one of that year.
    CHECK(Match(Named("A", 2000), {Made("tt7", "A", ""), Made("tt8", "A", "2000")}) == 1u);
    CHECK(Match(Named("A", 2000), {Made("tt7", "A", "")}) == 0u);
}

TEST_CASE("told: only what a title lacks is filled in") {
    Photon::Meta meta;
    std::string error;
    REQUIRE(Photon::ParseMeta(R"({"meta":{"id":"tt0000009","type":"series","name":"Show","releaseInfo":"2011-2019","description":"Told","poster":"https://p","cast":["A","B"],
        "links":[{"name":"D","category":"Directors","url":"x"},{"name":"C","category":"Cast","url":"x"}],
        "videos":[{"id":"tt0000009:1:2","title":"Two","season":1,"episode":2,"thumbnail":"https://t2","overview":"O"},{"id":"tt0000009:1:1","title":"One","season":1,"episode":1}]}})", &meta, &error));
    CHECK(meta.cast == std::vector<std::string> {"A", "B"});
    CHECK(meta.directors == std::vector<std::string> {"D"});
    Title title = Named("My Name", 0);
    title.kind = Title::Kind::Show, title.plot = "Mine";
    title.videos = {{"C:/s01e02.mkv", 1, 2, 2, ""}, {"C:/s01e09.mkv", 1, 9, 9, ""}};
    CHECK(Lacks(title));
    Fill(title, meta);
    CHECK(title.name == "My Name");
    CHECK(title.plot == "Mine");
    CHECK(title.year == 2011);
    CHECK(title.imdb == "tt0000009");
    CHECK(title.videos.size() == 2);
    CHECK(title.videos[0].title == "Two");
    CHECK(title.videos[0].still == "https://t2");
    CHECK(title.videos[1].title.empty());
    const Title whole = TitleOf(meta);
    REQUIRE(whole.videos.size() == 2);
    CHECK(whole.videos[0].id == "tt0000009:1:1");
    CHECK(whole.videos[0].path.empty());
}

TEST_CASE("told: how long an answer holds, and what is a picture") {
    CHECK(Photon::FreshFor(R"({"metas":[],"cacheMaxAge": 86400})") == 86400s);
    CHECK(Photon::FreshFor(R"({"cacheMaxAge":1,"metas":[]})") == 600s);
    CHECK(Photon::FreshFor(R"({"cacheMaxAge":99999999999999999999})") == std::chrono::hours(24 * 7));
    CHECK(Photon::FreshFor("{}") == 3600s);
    CHECK(Photon::PictureBytes("\xFF\xD8\xFF\xE0"));
    CHECK(Photon::PictureBytes(std::string_view("RIFF\0\0\0\0WEBP", 12)));
    CHECK_FALSE(Photon::PictureBytes("#EXTM3U\nfile:///c:/secret"));
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("catalogues");

namespace {

std::string Server() {
    REQUIRE_MESSAGE(std::getenv("GLASSIER_PREFERENCES") != nullptr, "run by Tests/TestAddon/Run.mjs");
    return std::getenv("TEST_ADDON");
}

template <typename Until>
bool Wait(Until until) {
    for (int i = 0; i < 500; ++i, std::this_thread::sleep_for(20ms))
        if (until()) return true;
    return false;
}

Photon::Addon At(const std::string& path) {
    Photon::Addon addOn;
    const Photon::Failure failure = Photon::Install(Server() + path + "/manifest.json", {}, &addOn);
    REQUIRE_MESSAGE(!failure, failure.text);
    return addOn;
}

} // namespace

TEST_CASE("catalogues: a page at a time, to the end, and one that fails holds back no other") {
    Photon::Catalogues catalogues([] {});
    catalogues.Ask({At("/fault/server"), At("")});
    REQUIRE(Wait([&] { return catalogues.Read().size() == 2; }));   // the one that must be searched is no row
    const std::string id = catalogues.Read()[0]->id;
    CHECK(catalogues.Read()[0]->metas.size() == 100);
    catalogues.More(id), catalogues.More(id);
    REQUIRE(Wait([&] { return catalogues.Read()[0]->metas.size() == 150; }));
    catalogues.More(id);
    REQUIRE(Wait([&] { return catalogues.Read()[0]->ended; }));
    CHECK(catalogues.Read()[0]->metas.size() == 150);
    CHECK(catalogues.Read()[1]->ended);   // it has no pages
    catalogues.Look("series", "lumen:show");
    REQUIRE(Wait([&] { return catalogues.Looked("series", "lumen:show") != nullptr; }));
    CHECK(catalogues.Looked("series", "lumen:show")->videos.size() == 5);
    catalogues.Ask({});
    CHECK(catalogues.Read().empty());
}

TEST_CASE("catalogues: an answer kept is not asked for again, and stands in when its server is gone") {
    const std::filesystem::path folder = std::filesystem::path(std::getenv("GLASSIER_PREFERENCES")) / "Answers";
    Photon::KeepIn(folder);
    const Photon::Addon addOn = At("/settings/kept");
    const Photon::Request request {"catalog", "movie", "free", {{"genre", "Animation"}}};
    const auto times = [&] {
        std::string log;
        REQUIRE_FALSE(Photon::Fetch(Server() + "/log", {}, &log));
        std::size_t count = 0;
        for (std::size_t at = 0; (at = log.find("/settings/kept/catalog/", at)) != std::string::npos; ++at) ++count;
        return count;
    };
    std::vector<Photon::Meta> metas;
    REQUIRE_FALSE(Photon::AskCatalog(addOn, request, {}, &metas));
    REQUIRE_FALSE(Photon::AskCatalog(addOn, request, {}, &metas));
    CHECK(metas.size() == 1);
    CHECK(times() == 1);
    // Old, it is asked for again; with no one there, it is better than nothing.
    for (const auto& file : std::filesystem::directory_iterator(folder)) {
        CHECK_FALSE(file.path().filename().string().contains("kept"));
        std::filesystem::last_write_time(file, std::filesystem::file_time_type::clock::now() - std::chrono::hours(24 * 30));
    }
    REQUIRE_FALSE(Photon::AskCatalog(addOn, request, {}, &metas));
    CHECK(times() == 2);
    Photon::Addon gone = addOn;
    gone.address = "http://127.0.0.1:1/manifest.json";
    Photon::KeepAnswer(Photon::RequestAddress(gone.address, request), R"({"metas":[{"id":"a","type":"movie","name":"A"}],"cacheMaxAge":0})");
    for (const auto& file : std::filesystem::directory_iterator(folder)) std::filesystem::last_write_time(file, std::filesystem::file_time_type::clock::now() - std::chrono::hours(24 * 30));
    metas.clear();
    CHECK_FALSE(Photon::AskCatalog(gone, request, {}, &metas, {.time = 3000ms}));
    CHECK(metas.size() == 1);
    // A playlist that says it is a picture is not kept as one.
    CHECK(Photon::FetchPicture(Server() + "/media/local.m3u8", {}).empty());
    Photon::KeepIn({});
}

TEST_CASE("catalogues: titles are completed, and shown at once when nothing answers") {
    std::vector<Title> titles {Named("Big Buck Bunny", 2008), Named("Nothing Like It", 1999)};
    int published = 0;
    Complete(titles, At(""), {}, [&](const std::vector<Title>&) { ++published; });
    CHECK(titles[0].imdb == "tt1254207");
    CHECK(titles[1].imdb.empty());
    std::vector<Title> alone {Named("Big Buck Bunny", 2008)};
    std::stop_source stop;
    const auto began = std::chrono::steady_clock::now();
    std::chrono::steady_clock::duration first {};
    Complete(alone, At("/fault/stall"), stop.get_token(), [&](const std::vector<Title>& so) {
        CHECK(so.size() == 1);
        first = std::chrono::steady_clock::now() - began;
        stop.request_stop();
    });
    CHECK(first > 0s);
    CHECK(first < 1s);
}

TEST_CASE("search: every add-on that can is asked, each title is there once, and one that fails is named") {
    Photon::Search search([] {});
    search.Ask({At("/fault/server"), At(""), At("/settings/other")}, "bunny", 0ms);
    CHECK(search.Asking());
    REQUIRE(Wait([&] { return !search.Asking(); }));
    REQUIRE(search.Read().size() == 1);
    REQUIRE(search.Read()[0]->metas.size() == 1);
    CHECK(search.Read()[0]->metas[0].name == "Big Buck Bunny");
    CHECK(search.Silent() == std::vector<std::string>{"Lumen Test Addon"});
    search.Ask({At("")}, "nothing has this name", 0ms);
    CHECK(search.Read().size() == 1);   // until it is known
    REQUIRE(Wait([&] { return !search.Asking(); }));
    CHECK(search.Read().empty());
    CHECK(search.Silent().empty());
}

TEST_CASE("add-ons: a title made whole keeps the words and pictures it was listed with, and gets its episodes") {
    Photon::Meta listed, whole;
    listed.type = whole.type = "series", listed.id = whole.id = "tt0412142";
    listed.name = "Dr. House", listed.poster = "a", listed.genres = {"Drama"}, listed.description = "O Dr. Gregory House...";
    whole.name = "House", whole.poster = "b", whole.background = "c", whole.genres = {"Mystery"}, whole.description = "An antisocial doctor.", whole.cast = {"Hugh Laurie"};
    Photon::Video episode;
    episode.id = "tt0412142:1:1", episode.title = "Pilot", episode.season = 1, episode.episode = 1;
    whole.videos = {episode};
    const Title title = Whole(TitleOf(listed), whole);
    CHECK(title.name == "Dr. House");
    CHECK(title.poster == "a");
    CHECK(title.backdrop == "c");
    CHECK(title.genres == std::vector<std::string>{"Drama"});
    CHECK(title.plot == "O Dr. Gregory House...");
    CHECK(title.cast == std::vector<std::string>{"Hugh Laurie"});
    REQUIRE(title.videos.size() == 1);
    CHECK(title.videos[0].title == "Pilot");
    whole.description = "O Dr. Gregory House \xC3\xA9 um m\xC3\xA9" "dico.";
    CHECK(Whole(TitleOf(listed), whole).plot == whole.description);   // the listed one was cut short
}

TEST_CASE("search: the letters on the way to the words are not sent, and none ends it") {
    const auto log = [] {
        std::string text;
        REQUIRE_FALSE(Photon::Fetch(Server() + "/log", {}, &text));
        return text;
    };
    const Photon::Addon addOn = At("/settings/typed");
    Photon::Search search([] {});
    for (const char* words : {"c", "cl", "cli", "clip"}) search.Ask({addOn}, words, 200ms);
    REQUIRE(Wait([&] { return !search.Asking(); }));
    CHECK(search.Read().size() == 1);
    CHECK(log().contains("/settings/typed/catalog/movie/find/search=clip.json"));
    CHECK_FALSE(log().contains("/settings/typed/catalog/movie/find/search=cli.json"));
    search.Ask({addOn}, "", 0ms);
    CHECK_FALSE(search.Asking());
    CHECK(search.Read().empty());
}

TEST_SUITE_END();

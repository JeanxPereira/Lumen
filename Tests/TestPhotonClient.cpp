// The addons asked over the network, against TestAddon (Tests/TestAddon/Run.mjs starts it).
#include "Photon/Client.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cstdlib>
#include <map>
#include <string>
#include <thread>
#include <vector>

using namespace Lumen::Photon;
using namespace std::chrono_literals;

TEST_SUITE_BEGIN("client");

namespace {

std::string Server() {
    const char* server = std::getenv("TEST_ADDON");
    REQUIRE_MESSAGE(server != nullptr, "run by Tests/TestAddon/Run.mjs");
    return server;
}

Addon At(const std::string& path) {
    Addon addon;
    const Failure failure = Install(Server() + path + "/manifest.json", {}, &addon);
    REQUIRE_MESSAGE(!failure, failure.text);
    return addon;
}

} // namespace

TEST_CASE("client: from the manifest to a film's streams") {
    const Addon addon = At("");
    CHECK(addon.manifest.id == "org.lumen.testaddon");
    std::vector<Meta> metas;
    REQUIRE_FALSE(AskCatalog(addon, {"catalog", "movie", "free", {}}, {}, &metas));
    REQUIRE(metas.size() == 100);
    CHECK(metas[0].name == "Big Buck Bunny");
    REQUIRE_FALSE(AskCatalog(addon, {"catalog", "movie", "free", {{"skip", "100"}}}, {}, &metas));
    CHECK(metas.size() == 50);   // fewer than 100: the last page
    REQUIRE_FALSE(AskCatalog(addon, {"catalog", "movie", "free", {{"genre", "Animation"}}}, {}, &metas));
    CHECK(metas.size() == 1);
    std::vector<StreamsAnswer> answers;
    AskStreams({addon}, "movie", "tt1254207", {}, [&](StreamsAnswer answer) { answers.push_back(std::move(answer)); });
    REQUIRE(answers.size() == 1);
    CHECK(answers[0].streams.size() == 3);
}

TEST_CASE("client: what is searched arrives as it was written") {
    const Addon addon = At("");
    for (const char* text : {"a&b=c", "50% + 1/2?", "a\xC3\xA7\xC3\xA3o #1", "o'hara (tv)"}) {
        std::vector<Meta> metas;
        const Request request {"catalog", "movie", "find", {{"search", text}}};
        REQUIRE_FALSE(AskCatalog(addon, request, {}, &metas));
        CHECK(metas.empty());
        std::string log;
        REQUIRE_FALSE(Fetch(Server() + "/log", {}, &log));
        CHECK(log.contains("/catalog/movie/find/search=" + EncodeComponent(text) + ".json"));
    }
    std::vector<Meta> metas;
    REQUIRE_FALSE(AskCatalog(addon, {"catalog", "movie", "find", {{"search", "buck bunny"}}}, {}, &metas));
    CHECK(metas.size() == 1);
}

TEST_CASE("client: a series, its next episode and its stream") {
    const std::vector<Addon> addons {At("")};
    Meta meta;
    REQUIRE_FALSE(AskMeta(addons, "series", "lumen:show", {}, &meta));
    REQUIRE(meta.videos.size() == 5);
    const Video* next = NextVideo(meta, "lumen:show:1:2", "2026-12-25T00:00:00.000Z");
    REQUIRE(next != nullptr);
    CHECK(next->id == "lumen:show:2:1");
    std::vector<Stream> first, second;
    AskStreams(addons, "series", "lumen:show:1:2", {}, [&](StreamsAnswer answer) { first = std::move(answer.streams); });
    AskStreams(addons, "series", next->id, {}, [&](StreamsAnswer answer) { second = std::move(answer.streams); });
    REQUIRE(first.size() == 2);
    const Stream* same = SameBinge(first[1], second);
    REQUIRE(same != nullptr);
    CHECK(same->name == "hls");
    CHECK(AskMeta(addons, "movie", "lumen:nothing", {}, &meta).fault == Fault::Unreadable);
    CHECK(AskMeta(addons, "movie", "tt1", {}, &meta).fault == Fault::NotFound);   // no addon to ask
}

TEST_CASE("client: settings in the address, subtitles, and an event for the addon") {
    const Addon addon = At("/settings/lang=pt%7Cq=1080p");
    std::vector<Subtitles> subtitles;
    AskSubtitles({addon}, {"subtitles", "movie", "tt1254207", {{"filename", "a b.mkv"}}}, {}, [&](SubtitlesAnswer answer) { subtitles = std::move(answer.subtitles); });
    REQUIRE(subtitles.size() == 1);
    std::string body;
    REQUIRE_FALSE(Fetch(subtitles[0].url, {}, &body));
    CHECK(body.contains("A line of subtitles"));
    const Request event {"player", "movie", "tt1254207", {{"action", "start"}, {"currentTime", "0"}, {"duration", "596000"}}};
    CHECK(addon.manifest.Supports(event));
    REQUIRE_FALSE(Fetch(RequestAddress(addon.address, event), {}, &body));
    REQUIRE_FALSE(Fetch(Server() + "/log", {}, &body));
    CHECK(body.contains("/settings/lang=pt%7Cq=1080p/subtitles/movie/tt1254207/filename=a%20b.mkv.json"));
    CHECK(body.contains("/player/movie/tt1254207/action=start&currentTime=0&duration=596000.json"));
}

TEST_CASE("client: addons that fail hold back no other, and each says why") {
    const std::vector<std::string> ways = {"stall", "server", "html", "huge", "cut", "loop", "local", "moved"};
    std::vector<Addon> addons;
    for (const std::string& way : ways) addons.push_back(At("/fault/" + way));
    addons.push_back(At(""));
    std::map<std::size_t, StreamsAnswer> answers;
    std::map<std::size_t, std::chrono::steady_clock::duration> took;
    const auto started = std::chrono::steady_clock::now();
    AskStreams(addons, "movie", "tt1254207", {}, [&](StreamsAnswer answer) { took[answer.addon] = std::chrono::steady_clock::now() - started, answers[answer.addon] = std::move(answer); }, {.time = 2000ms, .bytes = 100000});
    REQUIRE(answers.size() == addons.size());
    CHECK(answers[0].failure.fault == Fault::TimedOut);
    CHECK(took[0] < 3s);
    CHECK(answers[1].failure.fault == Fault::Server);
    CHECK(answers[2].failure.fault == Fault::Unreadable);
    CHECK(answers[3].failure.fault == Fault::TooLarge);
    CHECK(answers[4].failure);   // cut short: never an empty list
    CHECK(answers[5].failure);
    CHECK(answers[6].failure);   // a redirection to a file of the computer's
    CHECK(answers[7].streams.size() == 3);
    CHECK(answers[8].streams.size() == 3);
    CHECK(took[8] < 1s);
}

TEST_CASE("client: a request that is no longer wanted ends at once") {
    const Addon addon = At("/fault/stall");
    std::stop_source stop;
    const std::jthread later([&] { std::this_thread::sleep_for(200ms); stop.request_stop(); });
    const auto started = std::chrono::steady_clock::now();
    Fault fault = Fault::None;
    AskStreams({addon}, "movie", "tt1", stop.get_token(), [&](const StreamsAnswer& answer) { fault = answer.failure.fault; });
    CHECK(fault == Fault::Cancelled);
    CHECK(std::chrono::steady_clock::now() - started < 1s);
}

TEST_CASE("client: an address with nothing there") {
    Addon addon;
    CHECK(Install(Server() + "/nothing/manifest.json", {}, &addon).fault == Fault::NotFound);
    CHECK(Install("http://127.0.0.1:1/manifest.json", {}, &addon, {.time = 4000ms}));
    CHECK(Install("not an address", {}, &addon).fault == Fault::Unreadable);
}

TEST_SUITE_END();

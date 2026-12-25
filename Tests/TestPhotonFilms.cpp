// Films read ahead of their playing, and the add-ons asked for where a film is, against the server of TestAddon.
#include "Photon/FilmAhead.h"
#include "Photon/FindStreams.h"
#include "Photon/Streams.h"

extern "C" {
#include <libavcodec/packet.h>
#include <libavformat/avformat.h>
}

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>

using namespace Lumen::Photon;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

TEST_SUITE_BEGIN("films");

namespace {

std::string Server() {
    REQUIRE_MESSAGE(std::getenv("TEST_ADDON") != nullptr, "run by Tests/TestAddon/Run.mjs");
    return std::getenv("TEST_ADDON");
}

std::unique_ptr<FilmAhead> Opened(const char* name, AheadLimits limits = {}, const FilmLimits& film = {}) {
    Failure failure;
    auto opened = RemoteFilm::Open({Server() + "/media/" + name, {}}, {}, &failure, film);
    REQUIRE_MESSAGE(opened != nullptr, failure.text);
    return std::make_unique<FilmAhead>(std::move(opened), limits);
}

struct Played {
    int pictures = 0;
    double first = -1.0, last = -1.0;
    FilmAhead::Got end = FilmAhead::Got::Nothing;
    Failure failure;
};
// To the end, or `most` pictures.
Played Play(FilmAhead& film, int most = 1 << 30) {
    Played played;
    AVPacket* packet = av_packet_alloc();
    const Clock::time_point began = Clock::now();
    while (played.pictures < most && Clock::now() - began < 15s) {
        played.end = film.Take(packet, &played.failure);
        if (played.end == FilmAhead::Got::Nothing) {
            std::this_thread::sleep_for(2ms);
            continue;
        }
        if (played.end != FilmAhead::Got::Packet) break;
        const AVStream* stream = film.Format()->streams[packet->stream_index];
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            played.last = static_cast<double>(packet->pts) * av_q2d(stream->time_base);
            if (played.pictures++ == 0) played.first = played.last;
        }
        av_packet_unref(packet);
    }
    av_packet_free(&packet);
    return played;
}

template <typename Until>
bool Wait(Until until) {
    for (int i = 0; i < 1000; ++i, std::this_thread::sleep_for(5ms))
        if (until()) return true;
    return false;
}

Addon At(const std::string& path) {
    Addon addOn;
    const Failure failure = Install(Server() + path + "/manifest.json", {}, &addOn);
    REQUIRE_MESSAGE(!failure, failure.text);
    return addOn;
}

} // namespace

TEST_CASE("films: read ahead no further than the room, whole, and again from another place") {
    const auto film = Opened("clip.mp4", {.seconds = 5.0});
    CHECK(film->Has().packets == 0);
    film->Go(std::nullopt);
    REQUIRE(Wait([&] { return film->Has().all; }));
    CHECK(film->Has().seconds >= 4.5);
    CHECK(film->Has().seconds < 6.0);
    CHECK(Play(*film, 10).first == doctest::Approx(0.0));
    film->Halt();
    CHECK(film->Has().packets == 0);
    film->Go(20.0);
    const Played rest = Play(*film);
    CHECK(rest.end == FilmAhead::Got::End);
    CHECK(rest.first == doctest::Approx(20.0));
    CHECK(rest.pictures == 250);
    // The end is not the last word.
    film->Halt();
    film->Go(0.0);
    CHECK(Play(*film).pictures == 750);
}

TEST_CASE("films: a connection lost is told after what was read, and is no end") {
    const auto film = Opened("lost.mp4", {}, {.silence = 500ms, .reconnectSeconds = 1, .read = 2000ms});
    film->Go(std::nullopt);
    const Played played = Play(*film);
    CHECK(played.pictures > 20);
    CHECK(played.end == FilmAhead::Got::Failed);
    CHECK_FALSE(InWords(played.failure).empty());
}

TEST_CASE("films: a wait for the network ends at once when it is halted or let go") {
    auto film = Opened("stalled.mp4");
    film->Go(std::nullopt);
    REQUIRE(Wait([&] { return film->Has().packets > 20; }));
    std::this_thread::sleep_for(200ms);
    Clock::time_point began = Clock::now();
    film->Halt();
    CHECK(Clock::now() - began < 1s);
    // Halted as a seek begins, whose start forgets an interruption.
    for (int i = 0; i < 5; ++i) film->Go(25.0), film->Halt();
    film->Go(25.0);
    began = Clock::now();
    film.reset();
    CHECK(Clock::now() - began < 1s);
}

TEST_CASE("films: the first add-on that has a film is waited for, but not for long") {
    const Addon good = At(""), slow = At("/fault/stall"), broken = At("/fault/server");
    const Wanted clip {{"movie", "lumen:clip", "lumen:clip"}};
    CHECK(Offers({good}, "movie", "lumen:clip"));
    CHECK_FALSE(Offers({good}, "movie", "other:clip"));
    CHECK(FindStreams({broken, good}, clip, {}).streams.size() == 3);
    const Clock::time_point began = Clock::now();
    const FoundStreams found = FindStreams({slow, good, slow}, clip, {}, 300ms);
    REQUIRE(found.streams.size() == 3);
    CHECK(found.streams[0].name == "360p");
    CHECK(found.streams[2].requestHeaders.size() == 2);
    CHECK(Clock::now() - began >= 300ms);
    CHECK(Clock::now() - began < 2s);
    // One that comes after it is not waited for.
    const Clock::time_point again = Clock::now();
    CHECK(FindStreams({good, slow}, clip, {}).streams.size() == 3);
    CHECK(Clock::now() - again < 1s);
}

TEST_CASE("films: one goes on with the file it was, else with one of its group") {
    const Addon good = At(""), slow = At("/fault/stall");
    Wanted episode {{"series", "lumen:show", "lumen:show:1:2"}};
    const auto first = [&](const std::vector<Addon>& addOns) {
        const FoundStreams found = FindStreams(addOns, episode, {}, 300ms);
        REQUIRE(found.streams.size() == 2);
        return found.streams[0].name;
    };
    CHECK(first({good}) == "360p");
    episode.film.group = "lumen-hls";
    CHECK(first({good}) == "hls");
    episode.film.file = "clip.mp4";
    CHECK(first({good}) == "360p");
    // Found, no other is waited for, though it comes before; not found, one that is late is.
    Clock::time_point began = Clock::now();
    CHECK(first({slow, good}) == "360p");
    CHECK(Clock::now() - began < 250ms);
    episode.film.file = "gone.mp4";
    began = Clock::now();
    CHECK(first({good, slow}) == "hls");
    CHECK(Clock::now() - began >= 300ms);
}

TEST_CASE("films: the streams that come with what is told of a title are had again") {
    Wanted wanted {{"movie", "lumen:within", "lumen:within:film"}};
    CHECK(FindStreams({At("")}, wanted, {}).streams.empty());
    wanted.film.within = true;
    const FoundStreams found = FindStreams({At("")}, wanted, {});
    REQUIRE(found.streams.size() == 1);
    CHECK(found.streams[0].name == "within");
}

TEST_CASE("films: why there is none") {
    const Addon good = At("");
    const Wanted none {{"movie", "lumen:filler1", "lumen:filler1"}};
    CHECK(FindStreams({good}, none, {}).why == "None of your add-ons has it.");
    CHECK(FindStreams({At("/fault/server")}, none, {}).why == "Your add-ons did not answer.");
    Stream torrent;
    torrent.kind = Stream::Kind::Torrent, torrent.address = "0123";
    const FoundStreams found = FindStreams({good}, {{"movie", "lumen:clip", "lumen:clip"}, {torrent}}, {});
    CHECK(found.streams.empty());
    CHECK(found.why.contains("torrent"));
    CHECK(FindStreams({}, none, {}).why == "None of your add-ons has it.");
    std::stop_source stop;
    stop.request_stop();
    CHECK(FindStreams({At("/fault/stall")}, none, stop.get_token()).streams.empty());
}

TEST_CASE("films: every stream to choose from, as the add-ons answer") {
    Addon good = At(""), slow = At("/fault/stall"), broken = At("/fault/server");
    good.manifest.name = "Good", broken.manifest.name = "Broken";
    const Wanted many {{"movie", "lumen:many", "lumen:many"}};
    std::atomic<int> told = 0;
    Streams streams([&] { ++told; });
    CHECK_FALSE(streams.Read()->asking);
    streams.Ask({slow, broken, good}, many);
    CHECK(streams.Read()->asking);
    // One that is silent holds back no other.
    REQUIRE(Wait([&] { return !streams.Read()->groups.empty() && !streams.Read()->silent.empty(); }));
    CHECK(streams.Read()->asking);
    CHECK(told >= 1);
    streams.Ask({broken, good, good}, many);
    REQUIRE(Wait([&] { return streams.Read()->groups.size() == 2 && !streams.Read()->asking; }));
    const std::shared_ptr<const StreamList> list = streams.Read();
    CHECK(list->groups[0].addOn == "Good");
    CHECK(list->groups[0].streams.size() == 5);
    CHECK(list->torrents == 2);
    CHECK(list->silent == std::vector<std::string> {"Broken"});
    CHECK(list->why.empty());
    // The same film again: the list stays while they answer. Another: it goes at once.
    streams.Ask({slow, good}, many);
    std::this_thread::sleep_for(200ms);
    CHECK(streams.Read() == list);
    streams.Ask({good}, {{"movie", "lumen:filler1", "lumen:filler1"}});
    CHECK(streams.Read()->groups.empty());
    REQUIRE(Wait([&] { return !streams.Read()->asking; }));
    CHECK(streams.Read()->why == "None of your add-ons has it.");
    Wanted within {{"movie", "lumen:within", "lumen:within:film"}};
    within.film.within = true;
    streams.Ask({good}, within);
    REQUIRE(Wait([&] { return !streams.Read()->asking; }));
    REQUIRE(streams.Read()->groups.size() == 1);
    CHECK(streams.Read()->groups[0].addOn.empty());
    // Let go while one is silent.
    streams.Ask({slow}, many);
}

TEST_CASE("films: the stream that was chosen is the only one tried") {
    const Addon good = At("");
    Wanted chosen {{"movie", "lumen:clip", "lumen:clip"}};
    chosen.streams = {FindStreams({good}, chosen, {}).streams.at(1)};
    const FoundStreams found = FindStreams({good}, chosen, {});
    REQUIRE(found.streams.size() == 1);
    CHECK(found.streams[0].name == "hls");
}

TEST_SUITE_END();

// Against addons and films on the internet: Stremio's own, and Big Buck Bunny.
#include "Photon/Client.h"
#include "Photon/FindSubtitles.h"

extern "C" {
#include <libavcodec/packet.h>
#include <libavformat/avformat.h>
}

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <vector>

using namespace Lumen::Photon;

TEST_SUITE_BEGIN("live");

TEST_CASE("live: Cinemeta's catalogs, a film and a series") {
    Addon cinemeta;
    REQUIRE_FALSE(Install("https://v3-cinemeta.strem.io/manifest.json", {}, &cinemeta));
    std::vector<Meta> first, second;
    REQUIRE_FALSE(AskCatalog(cinemeta, {"catalog", "movie", "top", {}}, {}, &first));
    REQUIRE_FALSE(AskCatalog(cinemeta, {"catalog", "movie", "top", {{"skip", std::to_string(first.size())}}}, {}, &second));
    REQUIRE_FALSE(first.empty());
    REQUIRE_FALSE(second.empty());
    CHECK(first[0].id != second[0].id);
    MESSAGE("a page has " << first.size());
    Meta meta;
    REQUIRE_FALSE(AskMeta({cinemeta}, "movie", "tt1254207", {}, &meta));
    CHECK(meta.name == "Big Buck Bunny");
    CHECK(VideoToPlay(meta) == "tt1254207");
    REQUIRE_FALSE(AskMeta({cinemeta}, "series", "tt0944947", {}, &meta));
    REQUIRE_FALSE(meta.videos.empty());
    CHECK(meta.videos[0].id == "tt0944947:1:1");
    const Video* next = NextVideo(meta, "tt0944947:1:10", "2026-12-25T00:00:00.000Z");
    REQUIRE(next != nullptr);
    CHECK(next->id == "tt0944947:2:1");
    CHECK(AskMeta({cinemeta}, "movie", "tt99999999999", {}, &meta));
}

TEST_CASE("live: OpenSubtitles, for a film") {
    Addon addon;
    REQUIRE_FALSE(Install("https://opensubtitles-v3.strem.io/manifest.json", {}, &addon));
    std::vector<Subtitles> subtitles;
    FindSubtitles({addon}, {"movie", "tt0111161", "tt0111161"}, {}, {}, [&](std::vector<Subtitles> found) { subtitles = std::move(found); });
    REQUIRE_FALSE(subtitles.empty());
    CHECK_FALSE(subtitles[0].release.empty());
    const std::optional<Lumen::SubtitleCues> cues = ReadSubtitles(subtitles[0], {});
    REQUIRE(cues.has_value());
    CHECK(cues->Count() > 500);
}

TEST_CASE("live: the catalog of addons") {
    std::string body, error;
    REQUIRE_FALSE(Fetch("https://v3-cinemeta.strem.io/addon_catalog/all/community.json", {}, &body));
    std::vector<Listed> addons;
    REQUIRE_MESSAGE(ParseAddons(body, &addons, &error), error);
    CHECK(addons.size() > 5);
    MESSAGE(addons.size() << " addons listed");
}

TEST_CASE("live: a certificate of another host is refused") {
    // Of these servers some do not always answer: only a refusal of the certificate says something.
    Failure failure {Fault::TimedOut, ""};
    std::string body;
    for (int tries = 0; tries < 4 && !failure.text.contains("certificate"); ++tries) failure = Fetch("https://wrong.host.badssl.com/", {}, &body, {.time = std::chrono::seconds(4)});
    CHECK(failure);
    WARN_MESSAGE(failure.text.contains("certificate"), "not shown, the server was not reached: " << failure.text);
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("live-films");

TEST_CASE("live: Big Buck Bunny, over http and as a playlist over https") {
    for (const char* url : {"http://distribution.bbb3d.renderfarming.net/video/mp4/bbb_sunflower_1080p_30fps_normal.mp4", "https://test-streams.mux.dev/x36xhzz/x36xhzz.m3u8"}) {
        CAPTURE(url);
        Failure failure;
        const auto film = RemoteFilm::Open({url, {}}, {}, &failure);
        REQUIRE_MESSAGE(film != nullptr, failure.text);
        CHECK(static_cast<double>(film->Format()->duration) / AV_TIME_BASE > 600.0);
        REQUIRE_FALSE(film->Seek(300.0));
        AVPacket* packet = av_packet_alloc();
        REQUIRE(film->Read(packet, &failure) == RemoteFilm::Got::Packet);
        const double at = static_cast<double>(packet->pts) * av_q2d(film->Format()->streams[packet->stream_index]->time_base);
        CHECK(at == doctest::Approx(300.0).epsilon(0.05));
        av_packet_free(&packet);
    }
}

TEST_SUITE_END();

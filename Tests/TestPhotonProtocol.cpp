// The protocol with no network (Photon/Protocol.h).
#include "Photon/Protocol.h"
#include "Photon/Streams.h"
#include "Photon/Version.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace Lumen::Photon;

TEST_SUITE_BEGIN("protocol");

namespace {

Manifest Read(const char* json) {
    Manifest manifest;
    std::string error;
    REQUIRE_MESSAGE(ParseManifest(json, &manifest, &error), error);
    return manifest;
}

} // namespace

TEST_CASE("addresses: what may be typed for a manifest") {
    std::string error;
    CHECK(ManifestAddress("  https://a.org/manifest.json\n", &error) == "https://a.org/manifest.json");
    CHECK(ManifestAddress("stremio://a.org/x/manifest.json", &error) == "https://a.org/x/manifest.json");
    CHECK(ManifestAddress("http://127.0.0.1:7000/manifest.json?key=1#top", &error) == "http://127.0.0.1:7000/manifest.json?key=1");
    for (const char* wrong : {"", "   ", "https://a.org/", "file:///C:/manifest.json", "https://a.org/x?y=/manifest.json", "https://a.org/a b/manifest.json", "https://a.org/a\r\nX: y/manifest.json"}) {
        error.clear();
        CHECK_MESSAGE(ManifestAddress(wrong, &error).empty(), wrong);
        CHECK_FALSE(error.empty());
    }
}

TEST_CASE("addresses: a request's parts are encoded as encodeURIComponent does") {
    CHECK(EncodeComponent("aZ09-_.!~*'()") == "aZ09-_.!~*'()");
    CHECK(EncodeComponent("tt1:1:2 a/b&c=d+e%") == "tt1%3A1%3A2%20a%2Fb%26c%3Dd%2Be%25");
    CHECK(EncodeComponent("a\xC3\xA7\xC3\xA3o") == "a%C3%A7%C3%A3o");
    const std::string manifest = "https://a.org/manifest.json";
    CHECK(RequestAddress(manifest, {"stream", "series", "tt0944947:1:1", {}}) == "https://a.org/stream/series/tt0944947%3A1%3A1.json");
    CHECK(RequestAddress(manifest, {"catalog", "movie", "top", {{"search", "game of"}, {"skip", "100"}}}) == "https://a.org/catalog/movie/top/search=game%20of&skip=100.json");
    // The settings in the path and the key in the query both stay.
    CHECK(RequestAddress("https://a.org/x%7Cy/manifest.json?key=1", {"meta", "movie", "tt1", {}}) == "https://a.org/x%7Cy/meta/movie/tt1.json?key=1");
}

TEST_CASE("manifest: what a resource leaves out") {
    const Manifest manifest = Read(R"({"id":"a","name":"A","version":"1.0.0","types":["movie","series"],"idPrefixes":["tt"],
        "resources":["stream",{"name":"meta","types":["movie"],"idPrefixes":["x:"]},{"name":"subtitles","types":["movie"]},{"name":"player","idPrefixes":["tt"]}]})");
    CHECK(manifest.Supports({"stream", "series", "tt1:1:1", {}}));
    CHECK_FALSE(manifest.Supports({"stream", "series", "kitsu:1", {}}));
    CHECK_FALSE(manifest.Supports({"stream", "tv", "tt1", {}}));
    CHECK(manifest.Supports({"meta", "movie", "x:1", {}}));
    CHECK_FALSE(manifest.Supports({"meta", "movie", "tt1", {}}));
    // An object without prefixes takes every id, and one without types takes nothing: neither is the manifest's.
    CHECK(manifest.Supports({"subtitles", "movie", "kitsu:1", {}}));
    CHECK_FALSE(manifest.Supports({"player", "movie", "tt1", {}}));
    CHECK_FALSE(manifest.Supports({"library", "movie", "tt1", {}}));
}

TEST_CASE("manifest: a catalog is asked only with the extras it declares, and with those it requires") {
    const Manifest manifest = Read(R"({"id":"a","name":"A","types":["movie"],"resources":["catalog"],"catalogs":[
        {"type":"movie","id":"top","extra":[{"name":"genre","options":["Drama"],"optionsLimit":2},{"name":"skip","isRequired":true}]},
        {"type":"movie","id":"find","extra":[{"name":"search","isRequired":true}]},
        {"type":"movie","id":"old","extraSupported":["search","genre"],"extraRequired":["search"],"genres":["War"]},
        {"type":"movie","id":"top"},{"id":"no type"}]})");
    REQUIRE(manifest.catalogs.size() == 3);
    CHECK(manifest.Supports({"catalog", "movie", "top", {}}));   // skip is never required
    CHECK(manifest.Supports({"catalog", "movie", "top", {{"genre", "Drama"}, {"skip", "100"}}}));
    CHECK_FALSE(manifest.Supports({"catalog", "movie", "top", {{"search", "a"}}}));
    CHECK_FALSE(manifest.Supports({"catalog", "movie", "find", {}}));
    CHECK(manifest.Supports({"catalog", "movie", "find", {{"search", "a"}}}));
    CHECK_FALSE(manifest.Supports({"catalog", "movie", "old", {}}));
    CHECK(manifest.catalogs[0].Find("genre")->optionsLimit == 2);
    CHECK(manifest.catalogs[2].Find("genre")->options == std::vector<std::string> {"War"});
}

TEST_CASE("manifest: hints, and what is not a manifest") {
    const Manifest manifest = Read("\xEF\xBB\xBF" R"({"id":"a","name":"A","resources":[],"logo":null,"behaviorHints":{"adult":"true","p2p":true,"configurable":true}})");
    CHECK(manifest.adult);
    CHECK(manifest.p2p);
    CHECK(manifest.configurable);
    CHECK_FALSE(manifest.configurationRequired);
    Manifest none;
    std::string error;
    for (const char* wrong : {"", "[]", "<!DOCTYPE html>", R"({"id":"a"})", R"({"id":"a","name":"A"})", R"({"id":"a","name":"A","resources":[]} x)"}) CHECK_FALSE_MESSAGE(ParseManifest(wrong, &none, &error), wrong);
}

TEST_CASE("answers: a list that is null is empty, an entry that is wrong is left out, another answer is refused") {
    std::vector<Stream> streams;
    std::string error;
    CHECK(ParseStreams(R"({"streams":null,"cacheMaxAge":60})", &streams, &error));
    CHECK(streams.empty());
    CHECK(ParseStreams(R"({"streams":[{"name":"no source"},null,5,{"url":"https://a/b.mp4"},{"infoHash":"short"}]})", &streams, &error));
    CHECK(streams.size() == 1);
    CHECK_FALSE(ParseStreams(R"({"err":"handler error"})", &streams, &error));
    CHECK_FALSE(ParseStreams(R"({"streams":{}})", &streams, &error));
    Meta meta;
    CHECK_FALSE(ParseMeta(R"({"meta":null})", &meta, &error));
    CHECK_FALSE(ParseMeta(R"({"meta":{}})", &meta, &error));
}

TEST_CASE("streams: every kind of source, and which is played") {
    std::vector<Stream> streams;
    std::string error;
    REQUIRE(ParseStreams(R"({"streams":[
        {"name":"4K","title":"old text","url":"https://a/b.mkv","subtitles":[{"id":1,"lang":"por","url":"https://a/b.srt"},{"lang":"eng"}],
         "behaviorHints":{"notWebReady":true,"bingeGroup":"g","filename":"b.mkv","videoHash":"8e245d9679d31e12","videoSize":12909756000,"proxyHeaders":{"request":{"Referer":"https://a/","X":5}}}},
        {"ytId":"aqz-KE-bpKQ"},
        {"infoHash":"dd8255ecdc7ca55fb0bbf81323d87062db1f6d1c","fileIdx":1,"sources":["tracker:udp://t:80"],"description":"d","title":"t"},
        {"rarUrls":[{"url":"https://a/b.rar"}]},{"nzbUrl":"https://a/b.nzb"},{"playerFrameUrl":"https://a/"},{"externalUrl":"https://a/"},{"url":"rtmp://a/b"},{"url":"file:///C:/b.mp4"}]})", &streams, &error));
    REQUIRE(streams.size() == 9);
    using Kind = Stream::Kind;
    const std::vector<Kind> kinds = {Kind::Url, Kind::YouTube, Kind::Torrent, Kind::Archive, Kind::Usenet, Kind::Frame, Kind::External, Kind::Url, Kind::Url};
    for (std::size_t i = 0; i < kinds.size(); ++i) {
        CHECK(streams[i].kind == kinds[i]);
        CHECK(streams[i].Playable() == (i == 0));
    }
    CHECK(streams[0].description == "old text");
    CHECK(streams[0].videoSize == 12909756000u);
    CHECK(streams[0].requestHeaders == std::map<std::string, std::string> {{"Referer", "https://a/"}});
    REQUIRE(streams[0].subtitles.size() == 1);
    CHECK(streams[0].subtitles[0].id == "1");
    CHECK(streams[2].description == "d");
    CHECK(streams[2].fileIndex == 1);
    CHECK(SubtitlesRequest("movie", "tt1", streams[0]).extra == std::vector<Extra> {{"videoHash", "8e245d9679d31e12"}, {"videoSize", "12909756000"}, {"filename", "b.mkv"}});
    CHECK(SubtitlesRequest("movie", "tt1", streams[1]).extra.empty());
}

TEST_CASE("meta: the episodes in order, the specials last, and the one after") {
    Meta meta;
    std::string error;
    REQUIRE(ParseMeta(R"({"meta":{"id":"s","type":"series","name":"S","releaseInfo":2011,"imdbRating":9.2,"runtime":"57 min","videos":[
        {"id":"0:1","season":0,"episode":1},{"id":"2:1","name":"By name","season":2,"episode":1,"released":"2020-01-01T00:00:00.000Z"},{"id":"1:10","season":1,"episode":10},
        {"id":"1:2","season":1,"episode":2},{"id":"2:2","season":2,"episode":2,"released":"2999-01-01T00:00:00.000Z"},{"id":"1:2","season":1,"episode":2}]}})", &meta, &error));
    std::vector<std::string> order;
    for (const Video& video : meta.videos) order.push_back(video.id);
    CHECK(order == std::vector<std::string> {"1:2", "1:10", "2:1", "2:2", "0:1"});
    CHECK(meta.releaseInfo == "2011");
    CHECK(meta.rating == "9.2");
    CHECK(meta.videos[2].title == "By name");
    const std::string now = "2026-12-25T00:00:00.000Z";
    const auto after = [&](const char* id) { const Video* next = NextVideo(meta, id, now); return next != nullptr ? next->id : std::string(); };
    CHECK(after("1:2") == "1:10");
    CHECK(after("1:10") == "2:1");
    CHECK(after("2:1").empty());    // not released
    CHECK(after("2:2").empty());    // into the specials
    CHECK(after("unknown").empty());
    CHECK_FALSE(VideoToPlay(meta));
}

TEST_CASE("meta: what is played when nothing was chosen") {
    Meta meta;
    std::string error;
    REQUIRE(ParseMeta(R"({"meta":{"id":"tt1","type":"movie"}})", &meta, &error));
    CHECK(VideoToPlay(meta) == "tt1");
    REQUIRE(ParseMeta(R"({"meta":{"id":"tt1","type":"movie","behaviorHints":{"defaultVideoId":"tt2"}}})", &meta, &error));
    CHECK(VideoToPlay(meta) == "tt2");
    REQUIRE(ParseMeta(R"({"meta":{"id":"c","type":"tv","videos":[{"id":"programme"},{"id":"other"}]}})", &meta, &error));
    CHECK(VideoToPlay(meta) == "c");
    CHECK(NextVideo(meta, "programme", "2026") == nullptr);
    REQUIRE(ParseMeta(R"({"meta":{"id":"c","type":"channel","videos":[{"id":"old","released":"2020-01-01"},{"id":"new","released":"2021-01-01"}]}})", &meta, &error));
    CHECK(meta.videos[0].id == "new");
}

TEST_CASE("streams: the next episode goes on in the same binge group") {
    Stream playing, other, same;
    playing.bingeGroup = same.bingeGroup = "a-1080p", other.bingeGroup = "a-720p";
    const std::vector<Stream> next {other, same};
    CHECK(SameBinge(playing, next) == &next[1]);
    CHECK(SameBinge(Stream {}, {Stream {}}) == nullptr);
}

TEST_CASE("addon catalogs: the addons listed, without those of another transport") {
    std::vector<Listed> addons;
    std::string error;
    REQUIRE(ParseAddons(R"({"addons":[{"transportUrl":"https://a/manifest.json","manifest":{"id":"a","name":"A","resources":["stream"]}},{"transportUrl":"https://a/stremio/v1","manifest":{"id":"b","name":"B","resources":[]}}]})", &addons, &error));
    REQUIRE(addons.size() == 1);
    CHECK(addons[0].manifest.id == "a");
}

namespace {

Version Told(std::string name, std::string description, std::string filename = {}) {
    Stream stream;
    stream.name = std::move(name), stream.description = std::move(description), stream.filename = std::move(filename);
    return VersionOf(stream);
}

} // namespace

TEST_CASE("version: what an add-on's words say of a stream") {
    CHECK(Told("[RD+] Finder\n4k DV | HDR", "A.Film.2160p.REMUX-GROUP\n\U0001F464 89 \U0001F4BE 70.1 GB \u2699\uFE0F Tracker\nMulti Audio / \U0001F1EC\U0001F1E7 / \U0001F1E7\U0001F1F7") ==
          Version {"4K", "HDR \u00B7 DV", "70.1 GB", "A.Film.2160p.REMUX-GROUP", "89 seeders \u00B7 Tracker \u00B7 Multi Audio / GB / BR", "[RD+] Finder \u00B7 4k DV | HDR"});
    // The first size is the file's, a pack's comes after it; bold letters are letters.
    CHECK(Told("\U0001D5D9\U0001D5DB\U0001D5D7", "\U0001F4E6 2,1GiB / 14 GB") == Version {"1080p", "", "2,1 GB", "2,1GiB / 14 GB", "", "FHD"});
    // Without a description it is known by its file, then by its name, which is not said twice.
    CHECK(Told("720p", "", "A.Film.720p.mkv") == Version {"720p", "", "", "A.Film.720p.mkv", "", ""});
    CHECK(Told("CDN", "\U0001F4BE 700 MB") == Version {"", "", "700 MB", "CDN", "", ""});
    CHECK(Told("", "").title == "Unnamed");
    CHECK(Told("\xF0\x9F", "\xFF").title == "Unnamed");
}

TEST_CASE("version: the sharpness and the range, whoever says them") {
    CHECK(Told("x", "A.Film.1080p.UHD.BluRay.HDR10+").quality == "1080p");
    CHECK(Told("x", "A.Film.1080p.UHD.BluRay.HDR10+").range == "HDR10+");
    CHECK(Told("x", "A Film UHD Dolby Vision").quality == "4K");
    CHECK(Told("x", "A Film UHD Dolby Vision").range == "Dolby Vision");
    CHECK(Told("720p", "from 2160p").quality == "720p");
    CHECK(Told("x", "Vision of a Dolby").range.empty());
}

TEST_CASE("version: the kinds a list is narrowed to, the sharpest first") {
    const auto of = [](std::string name) { return SharpnessOf(Told(std::move(name), "")); };
    CHECK(of("2160p") == Sharpness::UltraHd);
    CHECK(of("1080i") == Sharpness::FullHd);
    CHECK(of("480p") == Sharpness::Standard);
    CHECK(of("CDN") == Sharpness::Unsaid);
    const std::vector<StreamGroup> groups{{"A", {}, {Sharpness::Unsaid, Sharpness::Hd}}, {"B", {}, {Sharpness::UltraHd, Sharpness::Hd}}};
    CHECK(SharpnessesOf(groups) == std::vector<Sharpness>{Sharpness::UltraHd, Sharpness::Hd, Sharpness::Unsaid});
    CHECK(SharpnessesOf({}).empty());
}

TEST_CASE("version: sizes") {
    CHECK(Told("x", "at 5 MB/s, 25 Mbps").size.empty());
    CHECK(Told("x", "2024 GBs").size.empty());
    CHECK(Told("4 GB", "words").size == "4 GB");
    CHECK(SizeText(70'100'000'000) == "70.1 GB");
    CHECK(SizeText(943'718'400) == "944 MB");
    CHECK(SizeText(1) == "1 KB");
    Stream stream;
    stream.description = "8 GB", stream.videoSize = 12'909'756'000;
    CHECK(VersionOf(stream).size == "12.9 GB");
}

TEST_SUITE_END();

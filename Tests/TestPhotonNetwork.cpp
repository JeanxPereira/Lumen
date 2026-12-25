// Films read from an address (Photon/Network.h), against the media TestAddon serves.
#include "Photon/Network.h"

extern "C" {
#include <libavcodec/packet.h>
#include <libavformat/avformat.h>
}

#include <doctest/doctest.h>

#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>

using namespace Lumen::Photon;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

TEST_SUITE_BEGIN("network");

namespace {

std::string Media(const char* name) {
    const char* server = std::getenv("TEST_ADDON");
    REQUIRE_MESSAGE(server != nullptr, "run by Tests/TestAddon/Run.mjs");
    return std::string(server) + "/media/" + name;
}

struct Watched {
    int pictures = 0;
    double first = -1.0, last = -1.0;   // seconds
    RemoteFilm::Got end = RemoteFilm::Got::Packet;
    Failure failure;
};

Watched Watch(RemoteFilm& film, int most = 1 << 30) {
    Watched watched;
    AVPacket* packet = av_packet_alloc();
    while (watched.pictures < most && (watched.end = film.Read(packet, &watched.failure)) == RemoteFilm::Got::Packet) {
        const AVStream* stream = film.Format()->streams[packet->stream_index];
        // What was read ahead of a stream before it was discarded still comes.
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && stream->discard != AVDISCARD_ALL) {
            watched.last = static_cast<double>(packet->pts) * av_q2d(stream->time_base);
            if (watched.pictures++ == 0) watched.first = watched.last;
        }
        av_packet_unref(packet);
    }
    av_packet_free(&packet);
    return watched;
}

std::unique_ptr<RemoteFilm> Opened(const FilmAddress& address, const FilmLimits& limits = {}) {
    Failure failure;
    auto film = RemoteFilm::Open(address, {}, &failure, limits);
    REQUIRE_MESSAGE(film != nullptr, address.url << ": " << failure.text);
    return film;
}

Failure Refusal(const FilmAddress& address, const FilmLimits& limits = {}) {
    Failure failure;
    CHECK(RemoteFilm::Open(address, {}, &failure, limits) == nullptr);
    return failure;
}

constexpr int kPictures = 750;   // thirty seconds at 25

} // namespace

TEST_CASE("film: read whole, and sought") {
    for (const char* name : {"clip.mp4", "moved.mp4", "hls/index.m3u8"}) {
        CAPTURE(name);
        const auto film = Opened({Media(name), {}});
        CHECK(static_cast<double>(film->Format()->duration) / AV_TIME_BASE == doctest::Approx(30.0).epsilon(0.01));
        const Watched all = Watch(*film);
        CHECK(all.pictures == kPictures);
        CHECK(all.end == RemoteFilm::Got::End);
        const double start = static_cast<double>(film->Format()->start_time) / AV_TIME_BASE;
        REQUIRE_FALSE(film->Seek(start + 20.5));
        const Watched some = Watch(*film, 1);
        CHECK(some.first - start == doctest::Approx(20.0).epsilon(0.03));
    }
}

TEST_CASE("film: a server without ranges is read from the start") {
    const auto film = Opened({Media("whole.mp4"), {}});
    CHECK(Watch(*film).pictures == kPictures);
}

TEST_CASE("film: a connection cut again and again is made again, and nothing is missing") {
    const auto film = Opened({Media("dropping.mp4"), {}});
    const Watched watched = Watch(*film);
    CHECK(watched.pictures == kPictures);
    CHECK(watched.end == RemoteFilm::Got::End);
}

TEST_CASE("film: a connection lost for good is a failure and not the film's end") {
    for (const char* name : {"lost.mp4", "lost.mkv", "lost.ts", "lost.avi"}) {
        CAPTURE(name);
        const auto film = Opened({Media(name), {}}, {.reconnectSeconds = 1, .read = 2000ms});
        const auto started = Clock::now();
        const Watched watched = Watch(*film);
        CHECK(Clock::now() - started < 4s);
        CHECK(watched.pictures > 0);
        CHECK(watched.pictures < kPictures);
        CHECK(watched.end == RemoteFilm::Got::Failed);
        CHECK(watched.failure);
    }
}

TEST_CASE("film: a connection that goes silent is made again") {
    const auto film = Opened({Media("stalling.mp4"), {}}, {.silence = 1000ms});
    const Watched watched = Watch(*film);
    CHECK(watched.pictures == kPictures);
    CHECK(watched.end == RemoteFilm::Got::End);
}

TEST_CASE("film: a read that waits is interrupted, and a seek goes on from there") {
    for (const char* name : {"stalled.mp4", "stalled.mkv", "stalled.ts", "stalled.avi"}) {
        CAPTURE(name);
        const auto film = Opened({Media(name), {}}, {.silence = 20000ms});
        Clock::time_point asked;
        Watched watched;
        {
            const std::jthread later([&] { std::this_thread::sleep_for(700ms); asked = Clock::now(); film->Interrupt(); });
            watched = Watch(*film);
        }
        CHECK(Clock::now() - asked < 500ms);
        CHECK(watched.end == RemoteFilm::Got::Interrupted);
        CHECK(watched.pictures < kPictures);
        // Near the end: what is left is less than the server gives before it goes silent.
        const double start = static_cast<double>(film->Format()->start_time) / AV_TIME_BASE;
        REQUIRE_FALSE(film->Seek(start + 28.5));
        const Watched after = Watch(*film, 10);
        CHECK(after.pictures == 10);
        CHECK(after.first - start == doctest::Approx(28.0).epsilon(0.05));
    }
}

TEST_CASE("film: closing while it opens does not wait") {
    std::stop_source stop;
    const std::jthread later([&] { std::this_thread::sleep_for(200ms); stop.request_stop(); });
    const auto started = Clock::now();
    Failure failure;
    CHECK(RemoteFilm::Open({Media("silent.mp4"), {}}, stop.get_token(), &failure) == nullptr);
    CHECK(failure.fault == Fault::Cancelled);
    CHECK(Clock::now() - started < 1s);
}

TEST_CASE("film: why it did not open") {
    CHECK(Refusal({Media("expired.mp4"), {}}).fault == Fault::Refused);
    CHECK(Refusal({Media("gone.mp4"), {}}).fault == Fault::NotFound);
    CHECK(Refusal({Media("page.mp4"), {}}).fault == Fault::Unreadable);
    CHECK(Refusal({Media("silent.mp4"), {}}, {.open = 1000ms}).fault == Fault::TimedOut);
}

TEST_CASE("film: the headers an addon asks for are sent, and one that hides others is not") {
    CHECK(Refusal({Media("guarded.mp4"), {}}).fault == Fault::Refused);
    const std::map<std::string, std::string> headers = {{"X-Lumen-Key", "open"}, {"Referer", "https://example.org/"}};
    const auto film = Opened({Media("guarded.mp4"), headers});
    CHECK(Watch(*film).pictures == kPictures);
    CHECK(Refusal({Media("guarded.mp4"), {{"Referer", "https://example.org/\r\nX-Lumen-Key: open"}}}).fault == Fault::Refused);
}

TEST_CASE("film: no file of the computer's is opened, by its address or by a playlist") {
    const char* clips = std::getenv("TEST_CLIPS");
    REQUIRE(clips != nullptr);
    const std::string path = std::string(clips) + "/clip.mp4";   // a film, that FFmpeg would read
    AVFormatContext* plain = nullptr;
    REQUIRE(avformat_open_input(&plain, path.c_str(), nullptr, nullptr) >= 0);
    avformat_close_input(&plain);
    CHECK(Refusal({path, {}}));
    CHECK(Refusal({"file:" + path, {}}));
    CHECK(Refusal({"concat:" + path, {}}));
    Failure failure;
    const auto film = RemoteFilm::Open({Media("local.m3u8"), {}}, {}, &failure);
    if (film) CHECK(Watch(*film).pictures == 0);
}

TEST_CASE("film: a certificate that is not valid is refused, the film's and a playlist's segments'") {
    const char* secure = std::getenv("TEST_ADDON_SECURE");
    REQUIRE(secure != nullptr);
    const std::string address = std::string(secure) + "/media/hls/index0.ts";
    // The server is there and FFmpeg, as it comes, takes it.
    AVFormatContext* plain = nullptr;
    REQUIRE(avformat_open_input(&plain, address.c_str(), nullptr, nullptr) >= 0);
    avformat_close_input(&plain);
    const auto served = [&] {
        std::string log;
        REQUIRE_FALSE(Fetch(Media("").substr(0, Media("").size() - 7) + "/log", {}, &log));
        std::size_t count = 0;
        for (std::size_t at = log.find("/media/hls/index0.ts"); at != std::string::npos; at = log.find("/media/hls/index0.ts", at + 1)) ++count;
        return count;
    };
    const std::size_t before = served();
    CHECK(before > 0);
    CHECK(Refusal({address, {}}, {.reconnectSeconds = 0}).text.contains("certificate"));
    std::string body;
    CHECK(Fetch(address, {}, &body).text.contains("certificate"));
    CHECK(Refusal({Media("badcertificate.m3u8"), {}}, {.reconnectSeconds = 0}));
    CHECK(served() == before);
}

TEST_CASE("film: of a playlist with several qualities, only the one kept is read") {
    const auto film = Opened({Media("master.m3u8"), {}});
    AVFormatContext* format = film->Format();
    REQUIRE(format->nb_programs == 2);
    const AVProgram* kept = format->programs[0];
    for (unsigned i = 0; i < format->nb_streams; ++i) format->streams[i]->discard = AVDISCARD_ALL;
    for (unsigned i = 0; i < kept->nb_stream_indexes; ++i) format->streams[kept->stream_index[i]]->discard = AVDISCARD_DEFAULT;
    CHECK(Watch(*film).pictures == kPictures);
    std::string log;
    REQUIRE_FALSE(Fetch(Media("").substr(0, Media("").size() - 7) + "/log", {}, &log));
    CHECK(log.contains("/media/hls/index14.ts"));
    CHECK_FALSE(log.contains("/media/low/index14.ts"));
}

TEST_SUITE_END();

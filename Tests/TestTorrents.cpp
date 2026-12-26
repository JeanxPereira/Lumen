// Films of torrents (Photon/Torrents.h), shared by a session of the test's own on this machine: nothing leaves it.
#include "Photon/Network.h"
#include "Photon/Sparse.h"
#include "Photon/Torrents.h"

extern "C" {
#include <libavcodec/packet.h>
#include <libavformat/avformat.h>
}

#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/create_torrent.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/session_params.hpp>
#include <libtorrent/torrent_info.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace Lumen::Photon;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

TEST_SUITE_BEGIN("torrents");

namespace {

constexpr int kPiece = 64 << 10;

std::vector<char> Bytes(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A folder with a short film, a longer one and words, whole on one side; empty on the other.
struct Shared {
    fs::path root, there, here;
    std::unique_ptr<lt::session> session;
    lt::torrent_handle handle;
    std::vector<char> torrent;
    std::string link;   // with where the one who shares it is

    Shared() {
        const char* clips = std::getenv("TEST_CLIPS");
        REQUIRE_MESSAGE(clips != nullptr, "run by Tests/TestAddon/Run.mjs");
        root = fs::temp_directory_path() / ("lumen-torrents-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        there = root / "there", here = root / "here";
        fs::create_directories(there / "Pack");
        fs::copy_file(fs::path(clips) / "clip.mkv", there / "Pack" / "Film.mkv");
        fs::copy_file(fs::path(clips) / "clip.mp4", there / "Pack" / "Other.mp4");
        std::ofstream(there / "Pack" / "Long.txt", std::ios::binary) << std::string(20 << 20, 'x');

        lt::file_storage files;
        lt::add_files(files, (there / "Pack").string());
        lt::create_torrent made(files, kPiece);
        lt::set_piece_hashes(made, there.string());
        lt::bencode(std::back_inserter(torrent), made.generate());

        lt::session_params params;
        params.settings.set_str(lt::settings_pack::listen_interfaces, "127.0.0.1:0");
        params.settings.set_bool(lt::settings_pack::enable_dht, false);
        params.settings.set_bool(lt::settings_pack::enable_lsd, false);
        params.settings.set_bool(lt::settings_pack::enable_upnp, false);
        params.settings.set_bool(lt::settings_pack::enable_natpmp, false);
        session = std::make_unique<lt::session>(params);
        lt::add_torrent_params seed;
        seed.ti = std::make_shared<lt::torrent_info>(torrent, lt::from_span);
        seed.save_path = there.string(), seed.flags = lt::torrent_flags::seed_mode;
        link = lt::make_magnet_uri(*seed.ti);
        handle = session->add_torrent(seed);
        for (int i = 0; i < 200 && session->listen_port() == 0; ++i) std::this_thread::sleep_for(10ms);
        link += "&x.pe=127.0.0.1:" + std::to_string(session->listen_port());
        Keep(1u << 30);
        PlayTorrents(true);
    }
    ~Shared() {
        PlayTorrents(false);
        KeepTorrentsIn({});
        session.reset();
        std::error_code failed;
        // A session that ended may hold a file a moment more.
        for (int i = 0; i < 50 && (fs::remove_all(root, failed), failed); ++i) std::this_thread::sleep_for(20ms);
    }
    void Keep(std::uint64_t most) const { KeepTorrentsIn({.folder = here, .most = most, .listen = "127.0.0.1:0", .abroad = false}); }
    int Index(const char* name) const {
        const lt::torrent_info info(torrent, lt::from_span);
        for (const lt::file_index_t each : info.files().file_range())
            if (info.files().file_name(each) == name) return static_cast<int>(each);
        return -1;
    }
    std::string LinkTo(const char* name) const { return link + "&so=" + std::to_string(Index(name)); }
    // Those who shared it go.
    void Leave() const { session->pause(); }
};

std::function<bool()> For(std::chrono::milliseconds time) {
    return [until = std::chrono::steady_clock::now() + time] { return std::chrono::steady_clock::now() >= until; };
}

std::vector<char> ReadFrom(TorrentFile& file, std::int64_t at, std::int64_t size) {
    std::vector<char> all;
    std::vector<std::uint8_t> some(50000);
    file.Seek(at);
    Failure failure;
    while (static_cast<std::int64_t>(all.size()) < size) {
        const int read = file.Read(some.data(), static_cast<int>(std::min<std::int64_t>(size - static_cast<std::int64_t>(all.size()), 50000)), &failure);
        if (read <= 0) break;
        all.insert(all.end(), some.begin(), some.begin() + read);
    }
    return all;
}

} // namespace

TEST_CASE("torrents: the film a link names, else the largest, and none while they are off") {
    Shared shared;
    Failure failure;
    {
        const auto named = TorrentFile::Open(shared.LinkTo("Other.mp4"), For(20s), &failure);
        REQUIRE_MESSAGE(named != nullptr, failure.text);
        CHECK(named->Name() == "Other.mp4");
        const std::vector<char> whole = Bytes(shared.there / "Pack" / "Other.mp4");
        CHECK(named->Size() == static_cast<std::int64_t>(whole.size()));
        CHECK(ReadFrom(*named, 0, named->Size()) == whole);
        CHECK(ReadFrom(*named, named->Size(), 1).empty());
    }
    {
        // The words are larger, and are no film.
        const auto largest = TorrentFile::Open(shared.link, For(20s), &failure);
        REQUIRE_MESSAGE(largest != nullptr, failure.text);
        CHECK(largest->Name() == (fs::file_size(shared.there / "Pack" / "Film.mkv") > fs::file_size(shared.there / "Pack" / "Other.mp4") ? "Film.mkv" : "Other.mp4"));
    }
    CHECK(TorrentFile::Open(shared.LinkTo("Long.txt"), For(20s), &failure) == nullptr);
    CHECK(failure.fault == Fault::NoFilm);
    CHECK(TorrentFile::Open("magnet:?xt=nothing", For(20s), &failure) == nullptr);
    CHECK(failure.fault == Fault::Unreadable);
    PlayTorrents(false);
    CHECK(TorrentFile::Open(shared.link, For(20s), &failure) == nullptr);
    CHECK(failure.fault == Fault::TorrentsOff);
}

TEST_CASE("torrents: a film is played and sought, and no more comes than its own file") {
    Shared shared;
    Failure failure;
    const auto film = RemoteFilm::Open({shared.LinkTo("Film.mkv"), {}}, {}, &failure);
    REQUIRE_MESSAGE(film != nullptr, failure.text);
    CHECK(film->Name() == "Film.mkv");
    AVPacket* packet = av_packet_alloc();
    const auto seconds = [&] {
        double at = -1.0;
        while (at < 0.0 && film->Read(packet, &failure) == RemoteFilm::Got::Packet) {
            const AVStream* stream = film->Format()->streams[packet->stream_index];
            if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) at = static_cast<double>(packet->pts) * av_q2d(stream->time_base);
            av_packet_unref(packet);
        }
        return at;
    };
    CHECK(seconds() == doctest::Approx(0.0).epsilon(0.1));
    CHECK_FALSE(film->Seek(20.0));
    CHECK(seconds() == doctest::Approx(20.0).epsilon(0.1));
    CHECK_FALSE(film->Seek(5.0));
    CHECK(seconds() == doctest::Approx(5.0).epsilon(0.2));
    int pictures = 0;
    while (seconds() >= 0.0) ++pictures;
    CHECK(pictures > 600);
    av_packet_free(&packet);
    // The words beside it take 20 MB.
    CHECK(TorrentsKept() < 2 * fs::file_size(shared.there / "Pack" / "Film.mkv"));
}

TEST_CASE("torrents: what arrived is there the next time, with no one to ask") {
    Shared shared;
    Failure failure;
    const std::vector<char> whole = Bytes(shared.there / "Pack" / "Film.mkv");
    {
        const auto film = TorrentFile::Open(shared.LinkTo("Film.mkv"), For(30s), &failure);
        REQUIRE_MESSAGE(film != nullptr, failure.text);
        CHECK(ReadFrom(*film, 0, film->Size()) == whole);
    }
    shared.Leave();
    CHECK(TorrentsKept() >= whole.size());
    {
        const auto film = TorrentFile::Open(shared.LinkTo("Film.mkv"), For(10s), &failure);
        REQUIRE_MESSAGE(film != nullptr, failure.text);
        CHECK(ReadFrom(*film, 0, film->Size()) == whole);
        ForgetTorrents();   // one that is open stays
        CHECK(TorrentsKept() >= whole.size());
    }
    ForgetTorrents();
    CHECK(TorrentsKept() == 0);
    // Then there is no one to tell what it is.
    CHECK(TorrentFile::Open(shared.LinkTo("Film.mkv"), For(300ms), &failure) == nullptr);
    CHECK_FALSE(failure);
    const auto lone = RemoteFilm::Open({shared.LinkTo("Film.mkv"), {}}, {}, &failure, {.open = 200ms});
    CHECK(lone == nullptr);
    CHECK(failure.fault == Fault::Unshared);
}

TEST_CASE("torrents: a film larger than what is kept plays to its end, and back") {
    Shared shared;
    constexpr std::uint64_t kMost = 2u << 20;
    shared.Keep(kMost);
    Failure failure;
    const std::vector<char> whole = Bytes(shared.there / "Pack" / "Film.mkv");
    REQUIRE(whole.size() > 2 * kMost);
    const auto film = TorrentFile::Open(shared.LinkTo("Film.mkv"), For(50s), &failure);
    REQUIRE_MESSAGE(film != nullptr, failure.text);
    std::uint64_t most = 0;
    std::vector<char> all;
    while (static_cast<std::int64_t>(all.size()) < film->Size()) {
        const std::vector<char> some = ReadFrom(*film, static_cast<std::int64_t>(all.size()), 500000);
        REQUIRE_FALSE(some.empty());
        all.insert(all.end(), some.begin(), some.end());
        most = std::max(most, TorrentsKept());
    }
    CHECK(all == whole);
    CHECK(most < 2 * kMost);
    CHECK(ReadFrom(*film, 0, 1000000) == std::vector<char>(whole.begin(), whole.begin() + 1000000));
}

TEST_CASE("torrents: a .torrent file, whose list is not asked for") {
    Shared shared;
    const fs::path file = shared.root / "Film.TORRENT";
    std::ofstream(file, std::ios::binary).write(shared.torrent.data(), static_cast<std::streamsize>(shared.torrent.size()));
    CHECK(IsTorrentFile(file));
    std::string error;
    const std::string link = MagnetOf(file, &error);
    REQUIRE_MESSAGE(IsMagnet(link), error);
    shared.Leave();
    Failure failure;
    const auto film = TorrentFile::Open(link, For(10s), &failure);
    REQUIRE_MESSAGE(film != nullptr, failure.text);
    CHECK(film->Size() > 0);
    std::ofstream(file, std::ios::binary) << "words";
    CHECK(MagnetOf(file, &error).empty());
    CHECK_FALSE(error.empty());
}

TEST_CASE("torrents: one who did not answer is soon asked again") {
    Shared shared;
    shared.Leave();
    const std::jthread later([&] {
        std::this_thread::sleep_for(1500ms);
        shared.session->resume();
    });
    Failure failure;
    CHECK(TorrentFile::Open(shared.LinkTo("Film.mkv"), For(12s), &failure) != nullptr);
}

TEST_CASE("torrents: a stream's address") {
    Stream stream;
    stream.kind = Stream::Kind::Torrent, stream.address = std::string(40, 'a'), stream.fileIndex = 3;
    stream.trackers = {"tracker:udp://a.org:80/x", "dht:" + std::string(40, 'a')};
    CHECK(AddressOf(stream).url == "magnet:?xt=urn:btih:" + std::string(40, 'a') + "&tr=udp%3A%2F%2Fa.org%3A80%2Fx&so=3");
    CHECK_FALSE(stream.Playable());
    PlayTorrents(true);
    CHECK(stream.Playable());
    PlayTorrents(false);
    CHECK(IsMagnet("MAGNET:?xt=urn:btih:0"));
    CHECK_FALSE(IsMagnet("https://a.org"));
}

TEST_SUITE_END();

#pragma once

// Films of torrents, by libtorrent, read while they arrive. The pieces the player reads next are asked for first, and no more than some way
// ahead of it; what arrived stays on the disk up to a size, the farthest from the playing and the oldest films going first. Off until the
// person turns them on: whoever shares a torrent sees the address of the others. Nothing is asked for or sent once no film of one is open.

#include "Photon/Network.h"
#include "Photon/Protocol.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace Lumen::Photon {

// Whether they are played. Any thread.
bool PlaysTorrents();
void PlayTorrents(bool on);
// What the person chose in the settings: read at the start, and kept.
void ReadTorrentsChoice();
void ChooseTorrents(bool on);

struct TorrentRules {
    std::filesystem::path folder = {};            // where what arrives is kept, a folder for each torrent; empty: none is opened
    std::uint64_t most = 10ull << 30;             // of the disk; never more than half of what is free
    std::string listen = "0.0.0.0:0,[::]:0";      // any port
    bool abroad = true;                           // others are looked for beyond the torrent's trackers (the DHT)
};
// Before the first is opened.
void KeepTorrentsIn(TorrentRules rules);
// The bytes the films kept take of the disk, and their end: those that are open stay.
std::uint64_t TorrentsKept();
void ForgetTorrents();

bool IsMagnet(std::string_view address);
bool IsTorrentFile(const std::filesystem::path& file);
// Where a stream's film is, for RemoteFilm: its address, or a torrent's as a magnet link that names the file in it.
FilmAddress AddressOf(const Stream& stream);
// The magnet link of a .torrent file, whose list of pieces is kept so that no one is asked for it. Empty and *error when it is not one.
std::string MagnetOf(const std::filesystem::path& file, std::string* error);

struct OpenTorrent;

// A film's file inside a torrent, as a file that is read. The reads wait for what has not arrived; one thread at a time.
class TorrentFile {
public:
    // The file the link names (so=), else the largest film. `stopped` is asked while it waits.
    static std::unique_ptr<TorrentFile> Open(const std::string& magnet, std::function<bool()> stopped, Failure* failure);
    ~TorrentFile();
    TorrentFile(const TorrentFile&) = delete;
    TorrentFile& operator=(const TorrentFile&) = delete;

    const std::string& Name() const { return name_; }
    std::int64_t Size() const { return size_; }
    std::int64_t At() const { return at_; }
    void Seek(std::int64_t at) { at_ = at; }
    // The bytes read, 0 at the file's end; -1 when it was stopped or failed, which *failure tells (none: it was stopped).
    int Read(std::uint8_t* to, int most, Failure* failure);

private:
    TorrentFile() = default;
    struct Source;
    std::shared_ptr<OpenTorrent> torrent_;
    std::unique_ptr<Source> source_;
    std::function<bool()> stopped_;
    std::string name_;
    std::int64_t size_ = 0, at_ = 0;
};

} // namespace Lumen::Photon

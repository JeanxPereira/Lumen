#pragma once

// What comes from the network, by FFmpeg's own http and https: an addon's answer read whole, and a film opened from an address, or from the
// others who share it when the address is a magnet link (Torrents.h).
// The addresses come from addons, which are not trusted: only http and https are opened (FFmpeg by itself would open a file's path), and
// certificates are verified, a playlist's segments' too (FFmpeg by itself takes any).

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>

struct AVDictionary;
struct AVFormatContext;
struct AVIOContext;
struct AVPacket;

namespace Lumen::Photon {

class TorrentFile;

enum class Fault {
    None,
    Cancelled,   // by the caller
    TimedOut,
    NotFound,    // 404
    Refused,     // any other 4xx: a link that expired, headers that are missing
    Server,      // 5xx
    TooLarge,
    Network,     // no connection, a connection lost, a certificate that is not valid
    Unreadable,  // it arrived and is not a film FFmpeg reads
    // A torrent's:
    Unshared,    // no one who has it answered in time
    NoFilm,      // it has none in it
    TorrentsOff, // the person has not turned them on
    Disk,        // what arrives could not be written
};

struct Failure {
    Fault fault = Fault::None;
    std::string text;
    explicit operator bool() const { return fault != Fault::None; }
};

struct FetchLimits {
    std::chrono::milliseconds time {15000};   // for all of it
    std::size_t bytes = 16u << 20;
};

// The body at `address`; redirections are followed. Blocks: for a thread that can wait.
Failure Fetch(const std::string& address, std::stop_token stop, std::string* body, const FetchLimits& limits = {});

struct FilmAddress {
    std::string url;
    std::map<std::string, std::string> headers;   // Stream::requestHeaders
};

struct FilmLimits {
    std::chrono::milliseconds open {30000};      // until the file's streams are known
    std::chrono::milliseconds silence {10000};   // without a byte, before the connection is made again
    int reconnectSeconds = 8;                    // the longest wait between tries
    std::chrono::milliseconds read {30000};      // for one packet or one seek, with every try: some formats read again after a failure
};

// A film read from an address: what avformat_open_input and av_read_frame do for a file, with what the network adds.
class RemoteFilm {
public:
    static std::unique_ptr<RemoteFilm> Open(const FilmAddress& film, std::stop_token stop, Failure* failure, const FilmLimits& limits = {});
    ~RemoteFilm();
    RemoteFilm(const RemoteFilm&) = delete;
    RemoteFilm& operator=(const RemoteFilm&) = delete;

    // The film's file in a torrent; empty for one from a server.
    std::string Name() const;
    // For the decoders; reading and seeking go through this class.
    AVFormatContext* Format() const { return format_; }

    enum class Got { Packet, End, Interrupted, Failed };
    // The next packet. End is the film's own end; a connection lost for good is Failed.
    Got Read(AVPacket* packet, Failure* failure);
    // To the key picture at or before `seconds` of the file's own time.
    Failure Seek(double seconds);
    // Any thread: a Read or Seek that waits for the network gives up now (Interrupted, Cancelled). Seek afterwards to read again.
    void Interrupt() { interrupted_ = true; }

private:
    RemoteFilm();
    static int Stopped(void* self);
    static int ReadTorrent(void* self, std::uint8_t* to, int most);
    static std::int64_t SeekTorrent(void* self, std::int64_t at, int from);
    Failure Explain(int code) const;

    AVFormatContext* format_ = nullptr;
    std::unique_ptr<TorrentFile> torrent_;
    AVIOContext* input_ = nullptr;   // the torrent's
    Failure lost_;                   // and why it could not be read
    std::stop_token stop_;
    std::atomic<bool> interrupted_ {false};
    std::optional<std::chrono::steady_clock::time_point> deadline_;
    std::chrono::milliseconds patience_ {};
    std::map<std::string, std::string> options_;
    int (*open_)(AVFormatContext*, AVIOContext**, const char*, int, AVDictionary**) = nullptr;
};

} // namespace Lumen::Photon

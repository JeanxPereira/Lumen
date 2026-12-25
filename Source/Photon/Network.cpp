#include "Photon/Network.h"

#include "Photon/Torrents.h"

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
}

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <utility>

namespace Lumen::Photon {

namespace {

using Clock = std::chrono::steady_clock;

// http carries the redirections, crypto and data the playlists' keys. No file, concat or pipe.
constexpr const char* kProtocols = "http,https,httpproxy,tcp,tls,crypto,data";
constexpr const char* kAgent = "Lumen";
constexpr int kPatience = 2;   // a torrent's time, in a server's: those who share it are found first

std::string TextOf(int code) {
    if (code == AVERROR(ETIMEDOUT) || code == AVERROR_EXIT) return "the server did not answer in time";
    // Schannel's refusals have no code of their own.
    if (code == AVERROR_UNKNOWN) return "the connection is not secure: its certificate was refused";
    std::array<char, AV_ERROR_MAX_STRING_SIZE> text {};
    av_strerror(code, text.data(), text.size());
    return text.data();
}

Fault FaultOf(int code) {
    switch (code) {
    // Interrupted, and not by the caller, whose word is looked at first: a deadline, that a reader of files may tell of only later.
    case AVERROR_EXIT:
    case AVERROR(ETIMEDOUT): return Fault::TimedOut;
    case AVERROR_HTTP_NOT_FOUND: return Fault::NotFound;
    case AVERROR_HTTP_BAD_REQUEST:
    case AVERROR_HTTP_UNAUTHORIZED:
    case AVERROR_HTTP_FORBIDDEN:
    case AVERROR_HTTP_TOO_MANY_REQUESTS:
    case AVERROR_HTTP_OTHER_4XX: return Fault::Refused;
    case AVERROR_HTTP_SERVER_ERROR: return Fault::Server;
    default: return Fault::Network;
    }
}

struct Options {
    AVDictionary* entries = nullptr;
    explicit Options(const std::map<std::string, std::string>& from) {
        for (const auto& [name, value] : from) av_dict_set(&entries, name.c_str(), value.c_str(), 0);
    }
    ~Options() { av_dict_free(&entries); }
    Options(const Options&) = delete;
    Options& operator=(const Options&) = delete;
};

std::string Micro(std::chrono::milliseconds time) { return std::to_string(std::chrono::microseconds(time).count()); }

// The headers as FFmpeg takes them. One with a line break would write headers of its own; Range and Host are the connection's.
std::string HeaderLines(const std::map<std::string, std::string>& headers) {
    std::string lines;
    for (const auto& [name, value] : headers) {
        const auto broken = [](const std::string& text) { return text.find_first_of(std::string_view("\r\n\0", 3)) != std::string::npos; };
        std::string lower = name;
        std::ranges::transform(lower, lower.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        if (name.empty() || name.contains(':') || broken(name) || broken(value) || lower == "range" || lower == "host" || lower == "connection") continue;
        lines += name + ": " + value + "\r\n";
    }
    return lines;
}

struct Wait {
    std::stop_token stop;
    Clock::time_point deadline;
    static int Over(void* self) {
        const auto* wait = static_cast<const Wait*>(self);
        return wait->stop.stop_requested() || Clock::now() >= wait->deadline ? 1 : 0;
    }
};

} // namespace

Failure Fetch(const std::string& address, std::stop_token stop, std::string* body, const FetchLimits& limits) {
    body->clear();
    Wait wait {std::move(stop), Clock::now() + limits.time};
    const AVIOInterruptCB over {&Wait::Over, &wait};
    const auto explain = [&](int code) {
        if (wait.stop.stop_requested()) return Failure {Fault::Cancelled, "cancelled"};
        if (Clock::now() >= wait.deadline) return Failure {Fault::TimedOut, "the addon did not answer in time"};
        return Failure {FaultOf(code), TextOf(code)};
    };
    Options options({{"protocol_whitelist", kProtocols}, {"tls_verify", "1"}, {"user_agent", kAgent}, {"rw_timeout", Micro(limits.time)}});
    AVIOContext* input = nullptr;
    int code = avio_open2(&input, address.c_str(), AVIO_FLAG_READ, &over, &options.entries);
    if (code < 0) return explain(code);
    std::array<unsigned char, 16384> piece;
    while ((code = avio_read_partial(input, piece.data(), static_cast<int>(piece.size()))) > 0) {
        if (body->size() + static_cast<std::size_t>(code) > limits.bytes) {
            avio_closep(&input);
            body->clear();
            return {Fault::TooLarge, "the answer is too large"};
        }
        body->append(reinterpret_cast<const char*>(piece.data()), static_cast<std::size_t>(code));
    }
    avio_closep(&input);
    if (code == 0 || code == AVERROR_EOF) return {};
    body->clear();
    return explain(code);
}

RemoteFilm::RemoteFilm() = default;

std::string RemoteFilm::Name() const { return torrent_ ? torrent_->Name() : std::string(); }

int RemoteFilm::ReadTorrent(void* self, std::uint8_t* to, int most) {
    auto* film = static_cast<RemoteFilm*>(self);
    const int read = film->torrent_->Read(to, most, &film->lost_);
    return read > 0 ? read : read == 0 ? AVERROR_EOF : film->lost_ ? AVERROR(EIO) : AVERROR_EXIT;
}

std::int64_t RemoteFilm::SeekTorrent(void* self, std::int64_t at, int from) {
    TorrentFile& file = *static_cast<RemoteFilm*>(self)->torrent_;
    if ((from & AVSEEK_SIZE) != 0) return file.Size();
    const int whence = from & ~AVSEEK_FORCE;
    if (whence != SEEK_SET && whence != SEEK_CUR && whence != SEEK_END) return AVERROR(EINVAL);
    const std::int64_t to = at + (whence == SEEK_CUR ? file.At() : whence == SEEK_END ? file.Size() : 0);
    if (to < 0) return AVERROR(EINVAL);
    file.Seek(to);
    return to;
}

int RemoteFilm::Stopped(void* self) {
    const auto* film = static_cast<const RemoteFilm*>(self);
    return film->interrupted_ || film->stop_.stop_requested() || (film->deadline_ && Clock::now() >= *film->deadline_) ? 1 : 0;
}

Failure RemoteFilm::Explain(int code) const {
    if (interrupted_ || stop_.stop_requested()) return {Fault::Cancelled, "cancelled"};
    if (lost_) return lost_;
    if (deadline_ && Clock::now() >= *deadline_) return torrent_ ? Failure {Fault::Unshared, "no one who shares it answered in time"} : Failure {Fault::TimedOut, "the server did not answer in time"};
    if (code == AVERROR_INVALIDDATA || code == AVERROR_EOF || code == AVERROR_STREAM_NOT_FOUND) return {Fault::Unreadable, "this is not a film that can be read"};
    return {FaultOf(code), TextOf(code)};
}

std::unique_ptr<RemoteFilm> RemoteFilm::Open(const FilmAddress& address, std::stop_token stop, Failure* failure, const FilmLimits& limits) {
    std::unique_ptr<RemoteFilm> film(new RemoteFilm());
    film->stop_ = std::move(stop);
    const bool torrent = IsMagnet(address.url);
    film->deadline_ = Clock::now() + limits.open * (torrent ? kPatience : 1);
    film->options_ = {{"protocol_whitelist", kProtocols}, {"tls_verify", "1"}, {"user_agent", kAgent}, {"rw_timeout", Micro(limits.silence)}, {"reconnect", "1"}, {"reconnect_on_network_error", "1"}, {"reconnect_delay_max", std::to_string(limits.reconnectSeconds)}};
    if (const std::string lines = HeaderLines(address.headers); !lines.empty()) film->options_["headers"] = lines;

    film->format_ = avformat_alloc_context();
    film->format_->interrupt_callback = {&RemoteFilm::Stopped, film.get()};
    film->format_->opaque = film.get();
    film->open_ = film->format_->io_open;
    // A playlist's own files are opened by its reader, which hands on some options and not the certificates' nor the reconnection's.
    film->format_->io_open = [](AVFormatContext* format, AVIOContext** input, const char* url, int flags, AVDictionary** given) {
        const auto* self = static_cast<const RemoteFilm*>(format->opaque);
        AVDictionary* options = nullptr;
        if (given != nullptr) av_dict_copy(&options, *given, 0);
        for (const auto& [name, value] : self->options_) av_dict_set(&options, name.c_str(), value.c_str(), 0);
        const int code = self->open_(format, input, url, flags, &options);
        av_dict_free(&options);
        return code;
    };
    std::string name = address.url;
    if (torrent) {
        film->torrent_ = TorrentFile::Open(address.url, [self = film.get()] { return Stopped(self) != 0; }, failure);
        if (!film->torrent_) {
            if (!*failure) *failure = film->interrupted_ || film->stop_.stop_requested() ? Failure {Fault::Cancelled, "cancelled"} : Failure {Fault::Unshared, "no one who shares it answered in time"};
            return nullptr;
        }
        constexpr int kPiece = 1 << 16;
        film->input_ = avio_alloc_context(static_cast<unsigned char*>(av_malloc(kPiece)), kPiece, 0, film.get(), &RemoteFilm::ReadTorrent, nullptr, &RemoteFilm::SeekTorrent);
        film->format_->pb = film->input_;
        // Its name says what it is; a playlist in a torrent names files that no one checked.
        film->format_->io_open = [](AVFormatContext*, AVIOContext**, const char*, int, AVDictionary**) { return AVERROR(EPERM); };
        name = film->torrent_->Name();
    }
    Options options(film->options_);
    // On failure the context is freed and format_ is null.
    int code = avformat_open_input(&film->format_, name.c_str(), nullptr, &options.entries);
    if (code >= 0) code = avformat_find_stream_info(film->format_, nullptr);
    if (code < 0) {
        *failure = film->Explain(code);
        return nullptr;
    }
    film->patience_ = limits.read * (torrent ? kPatience : 1);
    *failure = {};
    return film;
}

RemoteFilm::~RemoteFilm() {
    if (format_ != nullptr) avformat_close_input(&format_);
    if (input_ != nullptr) av_freep(&input_->buffer), avio_context_free(&input_);
}

RemoteFilm::Got RemoteFilm::Read(AVPacket* packet, Failure* failure) {
    deadline_ = Clock::now() + patience_;
    int code = av_read_frame(format_, packet);
    if (code >= 0) return Got::Packet;
    if (code == AVERROR_EOF && !interrupted_ && !stop_.stop_requested()) return Got::End;
    *failure = Explain(code);
    return failure->fault == Fault::Cancelled ? Got::Interrupted : Got::Failed;
}

Failure RemoteFilm::Seek(double seconds) {
    interrupted_ = false, lost_ = {};
    deadline_ = Clock::now() + patience_;
    const int code = av_seek_frame(format_, -1, static_cast<std::int64_t>(seconds * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD);
    return code < 0 ? Explain(code) : Failure {};
}

} // namespace Lumen::Photon

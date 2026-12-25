#include "Photon/FindStreams.h"

#include <algorithm>
#include <condition_variable>
#include <iterator>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace Lumen::Photon {

namespace {

bool Any(const std::vector<Stream>& streams) { return std::ranges::any_of(streams, &Stream::Playable); }

// How near a stream is to the one a film goes on with: the same file, one of its group, another.
int Away(const Stream& stream, const Film& film) {
    if (!film.file.empty() && FileOf(stream) == film.file) return 0;
    return !film.group.empty() && stream.bingeGroup == film.group ? 1 : 2;
}

} // namespace

std::optional<Film> FilmAfter(const Film& last, const Meta& meta, std::string_view now) {
    const Video* const next = NextVideo(meta, last.video, now);
    if (next == nullptr) return std::nullopt;
    Film film = last;
    film.video = next->id, film.season = next->season, film.episode = next->episode.value_or(0), film.still = next->thumbnail, film.within = !next->streams.empty();
    return film;
}

bool Offers(const std::vector<Addon>& addOns, const std::string& type, const std::string& id) {
    return std::ranges::any_of(addOns, [&](const Addon& each) { return each.manifest.Supports({"stream", type, id, {}}); });
}

std::string FileOf(const Stream& stream) { return !stream.videoHash.empty() ? stream.videoHash : stream.filename; }

std::vector<Stream> StreamsWithin(const std::vector<Addon>& addOns, const Wanted& wanted, std::stop_token stop) {
    const Film& film = wanted.film;
    if (!wanted.streams.empty() || !film.within) return wanted.streams;
    Meta meta;
    if (AskMeta(addOns, film.type, film.title, std::move(stop), &meta)) return {};
    const auto at = std::ranges::find(meta.videos, film.video, &Video::id);
    return at != meta.videos.end() ? at->streams : std::vector<Stream>();
}

std::string WhyNone(const std::vector<std::optional<StreamsAnswer>>& answers, bool nobody) {
    bool offered = false, torrents = false, answered = nobody;   // with no one to ask, no one was silent
    for (const std::optional<StreamsAnswer>& each : answers) {
        if (!each) continue;
        answered = answered || !each->failure || each->failure.fault == Fault::NotFound;
        for (const Stream& stream : each->streams) offered = true, torrents = torrents || stream.kind == Stream::Kind::Torrent;
    }
    return torrents   ? "Your add-ons only have it as a torrent. Settings, Add-ons turns them on."
           : offered  ? "Your add-ons only have it on another site or app."
           : answered ? "None of your add-ons has it."
                      : "Your add-ons did not answer.";
}

FoundStreams FindStreams(const std::vector<Addon>& addOns, const Wanted& wanted, std::stop_token stop, std::chrono::milliseconds grace) {
    const Film& film = wanted.film;
    std::vector<std::optional<StreamsAnswer>> answers(addOns.size());
    if (std::vector<Stream> within = StreamsWithin(addOns, wanted, stop); !within.empty()) {
        answers.assign(1, StreamsAnswer {0, {}, std::move(within)});
    } else {
        std::mutex mutex;
        std::condition_variable_any changed;
        std::stop_source enough;
        const std::stop_callback given(stop, [&] { enough.request_stop(); });
        // The nearest there can be to what it goes on with.
        const int nearest = !film.file.empty() ? 0 : !film.group.empty() ? 1 : 2;
        // Whether one has it, and none is left that comes before: the ones before it in the order, or any while what it goes on with was not
        // found. Under the mutex.
        const auto found = [&] { return std::ranges::any_of(answers, [](const auto& each) { return each && Any(each->streams); }); };
        const auto decided = [&] {
            bool near = nearest == 2;
            for (const auto& each : answers) near = near || (each && std::ranges::any_of(each->streams, [&](const Stream& stream) { return stream.Playable() && Away(stream, film) <= nearest; }));
            if (nearest < 2 && near) return true;
            for (std::size_t i = 0; i < addOns.size(); ++i) {
                if (!addOns[i].manifest.Supports({"stream", film.type, film.video, {}})) continue;
                if (!answers[i]) return false;
                if (near && Any(answers[i]->streams)) return true;
            }
            return false;
        };
        std::jthread late([&](std::stop_token over) {
            std::unique_lock<std::mutex> lock(mutex);
            if (changed.wait(lock, over, found) && !changed.wait_for(lock, over, grace, decided) && !over.stop_requested()) enough.request_stop();
        });
        AskStreams(addOns, film.type, film.video, enough.get_token(), [&](StreamsAnswer answer) {
            const std::lock_guard<std::mutex> lock(mutex);
            const std::size_t at = answer.addon;
            answers[at] = std::move(answer);
            if (decided()) enough.request_stop();
            changed.notify_all();
        });
    }
    FoundStreams result;
    for (const std::optional<StreamsAnswer>& each : answers)
        if (each) std::ranges::copy_if(each->streams, std::back_inserter(result.streams), &Stream::Playable);
    std::ranges::stable_sort(result.streams, {}, [&](const Stream& stream) { return Away(stream, film); });
    if (result.streams.empty()) result.why = WhyNone(answers, !film.within && !Offers(addOns, film.type, film.video));
    return result;
}

std::string InWords(const Failure& failure) {
    switch (failure.fault) {
    case Fault::None:
    case Fault::Cancelled: return {};
    case Fault::TimedOut: return "The server did not answer in time.";
    case Fault::NotFound: return "The server no longer has it.";
    case Fault::Refused: return "The server refused it: its link may have expired.";
    case Fault::Server: return "The server has a problem of its own.";
    case Fault::TooLarge:
    case Fault::Unreadable: return "What the server sent is not a film.";
    case Fault::Unshared: return "No one who shares it answered in time.";
    case Fault::NoFilm: return "There is no film in this torrent.";
    case Fault::TorrentsOff: return "Torrents are off. Settings, Add-ons turns them on.";
    case Fault::Disk: return "The disk is full or cannot be written to.";
    case Fault::Network: break;
    }
    return "The connection to the server was lost or refused.";
}

} // namespace Lumen::Photon

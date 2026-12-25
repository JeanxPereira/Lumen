#include "Catalogue/Told.h"

#include "Catalogue/FileName.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>

namespace Lumen {

namespace {

int YearOf(const Photon::Meta& meta) {
    for (const std::string* const text : {&meta.releaseInfo, &meta.released}) {
        int year = 0;
        if (text->size() >= 4 && std::from_chars(text->data(), text->data() + 4, year).ptr == text->data() + 4 && year > 1800) return year;
    }
    return 0;
}

bool Imdb(const std::string& id) { return id.size() > 4 && id.starts_with("tt") && id.find_first_not_of("0123456789", 2) == std::string::npos; }

void Give(std::string& to, const std::string& from) {
    if (to.empty()) to = from;
}

const char* TypeOf(const Title& title) { return title.kind == Title::Kind::Show ? "series" : "movie"; }

} // namespace

Title TitleOf(const Photon::Meta& meta) {
    Title title;
    title.kind = meta.type == "series" ? Title::Kind::Show : Title::Kind::Film;
    title.id = "add-on " + meta.type + "/" + meta.id, title.name = meta.name;
    for (const Photon::Video& each : meta.videos) {
        if (title.kind != Title::Kind::Show || !each.season) continue;
        Video video;
        video.season = each.season, video.episode = video.lastEpisode = each.episode.value_or(0);
        video.id = each.id, video.title = each.title, video.still = each.thumbnail, video.plot = each.overview, video.released = each.released;
        title.videos.push_back(std::move(video));
    }
    Fill(title, meta);
    return title;
}

Title Whole(const Title& listed, const Photon::Meta& meta) {
    Title whole = TitleOf(meta);
    const auto keep = [](std::string& to, const std::string& from) {
        if (!from.empty()) to = from;
    };
    std::string_view begun = listed.plot;
    for (const std::string_view cut : {"...", "\xE2\x80\xA6"})
        if (begun.ends_with(cut)) begun.remove_suffix(cut.size());
    if (!whole.plot.starts_with(begun)) whole.plot = listed.plot;
    keep(whole.name, listed.name), keep(whole.poster, listed.poster), keep(whole.backdrop, listed.backdrop), keep(whole.logo, listed.logo);
    if (!listed.genres.empty()) whole.genres = listed.genres;
    return whole;
}

std::optional<std::size_t> Match(const Title& title, const std::vector<Photon::Meta>& results) {
    const std::string key = TitleKey(title.name);
    for (const int away : {0, 1})   // a film of a year's end has either
        for (std::size_t i = 0; i < results.size(); ++i) {
            if (TitleKey(results[i].name) != key) continue;
            const int year = YearOf(results[i]);
            if (title.year == 0 || year == 0 ? away == 1 || title.year == 0 : std::abs(year - title.year) == away) return i;
        }
    if (title.year != 0)
        for (std::size_t i = 0; i < results.size() && i < 2; ++i)
            if (YearOf(results[i]) == title.year) return i;
    return std::nullopt;
}

void Fill(Title& title, const Photon::Meta& meta) {
    if (Imdb(meta.id)) Give(title.imdb, meta.id);
    Give(title.poster, meta.poster), Give(title.backdrop, meta.background), Give(title.logo, meta.logo), Give(title.plot, meta.description);
    Give(title.rating, meta.rating), Give(title.runtime, meta.runtime);
    if (title.year == 0) title.year = YearOf(meta);
    if (title.genres.empty()) title.genres = meta.genres;
    if (title.directors.empty()) title.directors = meta.directors;
    if (title.cast.empty()) title.cast = meta.cast;
    for (Video& video : title.videos) {
        if (!video.season) continue;
        const auto told = std::ranges::find_if(meta.videos, [&](const Photon::Video& each) { return each.season == video.season && each.episode == video.episode; });
        if (told == meta.videos.end()) continue;
        Give(video.title, told->title), Give(video.plot, told->overview), Give(video.still, told->thumbnail);
    }
}

bool Lacks(const Title& title) {
    return title.poster.empty() || title.backdrop.empty() || title.plot.empty() || std::ranges::any_of(title.videos, [](const Video& video) { return video.season && (video.title.empty() || video.still.empty()); });
}

void Complete(std::vector<Title>& titles, const Photon::Addon& from, std::stop_token stop, const std::function<void(const std::vector<Title>&)>& publish) {
    constexpr int kAtOnce = 4, kUnanswered = 4;   // so many failures one after another: there is no network
    constexpr std::chrono::hours kHolds {24 * 14};   // a film is the same one for longer than the answer says
    std::mutex mutex;
    std::atomic<std::size_t> next {0};
    std::atomic<int> unanswered {0};
    std::condition_variable ended;
    int working = kAtOnce;
    bool filled = true;   // since it was last published; the titles as they came are published too
    const auto over = [&] { return stop.stop_requested() || unanswered >= kUnanswered; };
    const auto answered = [&](const Photon::Failure& failure) {
        const bool silent = failure.fault == Photon::Fault::Network || failure.fault == Photon::Fault::TimedOut || failure.fault == Photon::Fault::Server;
        if (silent) ++unanswered;
        else unanswered = 0;
        return !failure;
    };
    const auto catalog = [&](const std::string& type) {
        const auto found = std::ranges::find_if(from.manifest.catalogs, [&](const Photon::Catalog& each) { return each.type == type && each.Accepts({{"search", "x"}}); });
        return found != from.manifest.catalogs.end() ? found->id : std::string();
    };
    const auto work = [&] {
        for (std::size_t i = next++; i < titles.size() && !over(); i = next++) {
            Title title;
            {
                const std::lock_guard<std::mutex> lock(mutex);
                title = titles[i];
            }
            if (!Lacks(title)) continue;
            const std::string type = TypeOf(title);
            if (title.imdb.empty()) {
                const std::string id = catalog(type);
                std::vector<Photon::Meta> results;
                if (id.empty() || !answered(Photon::AskCatalog(from, {"catalog", type, id, {{"search", title.name}}}, stop, &results, {}, kHolds))) continue;
                const std::optional<std::size_t> match = Match(title, results);
                if (!match) continue;
                Fill(title, results[*match]);   // what the search says, should there be no more
                title.imdb = results[*match].id;
            }
            Photon::Meta meta;
            if (answered(Photon::AskMeta({from}, type, title.imdb, stop, &meta, {}, kHolds))) Fill(title, meta);
            const std::lock_guard<std::mutex> lock(mutex);
            titles[i] = std::move(title), filled = true;
        }
        const std::lock_guard<std::mutex> lock(mutex);
        --working;
        ended.notify_all();
    };
    std::vector<std::jthread> workers;
    for (int i = 0; i < kAtOnce; ++i) workers.emplace_back(work);
    // By the clock and not by the answers: without a network the person's own films do not wait for one.
    std::unique_lock<std::mutex> lock(mutex);
    for (std::chrono::milliseconds wait {300}; !ended.wait_for(lock, wait, [&] { return working == 0; }); wait = std::chrono::seconds(2))
        if (std::exchange(filled, false) && !stop.stop_requested()) publish(titles);
}

} // namespace Lumen

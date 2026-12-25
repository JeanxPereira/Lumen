#include "Photon/Search.h"

#include <condition_variable>
#include <mutex>
#include <set>
#include <stop_token>
#include <thread>
#include <utility>

namespace Lumen::Photon {

namespace {

std::vector<Catalog> Searchable(const Manifest& manifest) {
    std::vector<Catalog> all;
    for (const Catalog& catalog : manifest.catalogs)
        if ((catalog.type == "movie" || catalog.type == "series") && catalog.Accepts({{"search", "words"}})) all.push_back(catalog);
    return all;
}

} // namespace

struct Search::Board {
    struct Asked {
        std::string name;
        std::vector<Listing> found;
        bool failed = false;
    };
    mutable std::mutex mutex;
    std::function<void()> changed;
    std::stop_source stop;        // the words'
    std::vector<Asked> asked;     // the add-ons, in their order
    std::size_t waited = 0;       // how many of them have more to say
    Listings shown;

    // After an answer, under the lock.
    void Tell() {
        Listings now;
        std::set<std::string> known;
        for (const Asked& each : asked)
            for (const Listing& listing : each.found) {
                Listing kept = listing;
                std::erase_if(kept.metas, [&](const Meta& meta) { return !known.insert(listing.type + "/" + meta.id).second; });
                if (!kept.metas.empty()) now.push_back(std::make_shared<const Listing>(std::move(kept)));
            }
        if (!now.empty() || waited == 0) shown = std::move(now);
        if (changed) changed();
    }
};

Search::Search(std::function<void()> changed) : board_(std::make_shared<Board>()) { board_->changed = std::move(changed); }

Search::~Search() {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->changed = nullptr;
    board_->stop.request_stop();
}

void Search::Ask(std::vector<Addon> addOns, std::string words, std::chrono::milliseconds after) {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->stop.request_stop();
    board_->stop = {};
    board_->asked.clear();
    std::erase_if(addOns, [](const Addon& addOn) { return Searchable(addOn.manifest).empty(); });
    if (words.empty()) addOns.clear();
    for (const Addon& addOn : addOns) board_->asked.push_back({addOn.manifest.name, {}, false});
    board_->waited = addOns.size();
    if (addOns.empty()) return board_->shown.clear();
    std::thread([board = board_, addOns = std::move(addOns), words = std::move(words), after, stop = board_->stop.get_token()] {
        {
            std::mutex alone;
            std::unique_lock<std::mutex> wait(alone);
            std::condition_variable_any().wait_for(wait, stop, after, [] { return false; });
        }
        if (stop.stop_requested()) return;
        for (std::size_t i = 0; i < addOns.size(); ++i)
            std::thread([board, addOn = addOns[i], words, i, stop] {
                const std::vector<Catalog> catalogs = Searchable(addOn.manifest);
                for (std::size_t j = 0; j < catalogs.size(); ++j) {
                    const Catalog& catalog = catalogs[j];
                    // The words are in its name: what is kept of a shelf is not the next search's.
                    Listing listing{addOn.address + " " + catalog.type + " " + catalog.id + " search " + words, addOn.manifest.name, catalog.name, catalog.type, {}, true};
                    const Failure failure = AskCatalog(addOn, {"catalog", catalog.type, catalog.id, {{"search", words}}}, stop, &listing.metas);
                    const std::lock_guard<std::mutex> lock(board->mutex);
                    if (stop.stop_requested()) return;
                    if (failure) board->asked[i].failed = true;
                    else board->asked[i].found.push_back(std::move(listing));
                    if (j + 1 == catalogs.size()) --board->waited;
                    board->Tell();
                }
            }).detach();
    }).detach();
}

Listings Search::Read() const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    return board_->shown;
}

bool Search::Asking() const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    return board_->waited > 0;
}

std::vector<std::string> Search::Silent() const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    std::vector<std::string> names;
    for (const Board::Asked& each : board_->asked)
        if (each.failed) names.push_back(each.name);
    return names;
}

} // namespace Lumen::Photon

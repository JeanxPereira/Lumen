#include "Photon/Catalogues.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <set>
#include <stop_token>
#include <thread>
#include <utility>

namespace Lumen::Photon {

namespace {

// What is not there already goes last; whether there was any.
bool Append(std::vector<Meta>& to, std::vector<Meta> more) {
    std::set<std::string> known;
    for (const Meta& meta : to) known.insert(meta.id);
    const std::size_t before = to.size();
    for (Meta& meta : more)
        if (known.insert(meta.id).second) to.push_back(std::move(meta));
    return to.size() > before;
}

std::string TitleOf(const std::string& type, const std::string& id) { return type + "/" + id; }

} // namespace

struct Catalogues::Board {
    struct Slot {
        Addon addOn;
        Catalog catalog;
        std::shared_ptr<const Listing> read;   // null until it answered
        bool asking = false;                   // the next page is on its way
    };
    mutable std::mutex mutex;
    std::function<void()> changed;
    std::stop_source stop;             // the first pages'
    std::stop_source over;             // everything's
    std::vector<Addon> addOns;
    std::vector<Slot> slots;
    std::map<std::string, std::shared_ptr<const Meta>> looked;   // null: on its way
    std::set<std::string> unknown;     // what no one told of

    Slot* Find(const std::string& id) {
        const auto at = std::ranges::find_if(slots, [&](const Slot& slot) { return IdOf(slot) == id; });
        return at != slots.end() ? &*at : nullptr;
    }
    static std::string IdOf(const Slot& slot) { return slot.addOn.address + " " + slot.catalog.type + " " + slot.catalog.id; }
    void Tell() const {
        if (changed) changed();
    }
};

Catalogues::Catalogues(std::function<void()> changed) : board_(std::make_shared<Board>()) { board_->changed = std::move(changed); }

Catalogues::~Catalogues() {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->changed = nullptr;
    board_->stop.request_stop(), board_->over.request_stop();
}

void Catalogues::Ask(std::vector<Addon> addOns) {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->stop.request_stop();
    board_->stop = {};
    std::vector<Board::Slot> before = std::exchange(board_->slots, {});
    for (const Addon& addOn : addOns)
        for (const Catalog& catalog : addOn.manifest.catalogs) {
            // One that wants something chosen first (a genre, a search) is no row of its own.
            if ((catalog.type != "movie" && catalog.type != "series") || !catalog.Accepts({})) continue;
            Board::Slot slot {addOn, catalog, nullptr, false};
            const auto old = std::ranges::find_if(before, [&](const Board::Slot& other) { return Board::IdOf(other) == Board::IdOf(slot); });
            if (old != before.end()) slot.read = old->read, slot.asking = old->asking;
            board_->slots.push_back(std::move(slot));
        }
    board_->addOns = std::move(addOns);
    for (const Addon& addOn : board_->addOns) {
        std::vector<Board::Slot> asked;
        for (const Board::Slot& slot : board_->slots)
            if (slot.addOn.address == addOn.address && !slot.read) asked.push_back(slot);
        if (asked.empty()) continue;
        // One after another of an add-on, all the add-ons at once.
        std::thread([board = board_, asked = std::move(asked), stop = board_->stop.get_token()] {
            for (const Board::Slot& slot : asked) {
                Listing listing {Board::IdOf(slot), slot.addOn.manifest.name, slot.catalog.name, slot.catalog.type, {}, false};
                std::vector<Meta> metas;
                const Failure failure = AskCatalog(slot.addOn, {"catalog", slot.catalog.type, slot.catalog.id, {}}, stop, &metas);
                const std::lock_guard<std::mutex> lock(board->mutex);
                if (stop.stop_requested()) return;
                Board::Slot* const there = board->Find(listing.id);
                if (failure || there == nullptr) continue;
                Append(listing.metas, std::move(metas));
                listing.ended = slot.catalog.Find("skip") == nullptr;
                there->read = std::make_shared<const Listing>(std::move(listing));
                board->Tell();
            }
        }).detach();
    }
    board_->Tell();
}

Listings Catalogues::Read() const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    Listings all;
    for (const Board::Slot& slot : board_->slots)
        if (slot.read && !slot.read->metas.empty()) all.push_back(slot.read);
    return all;
}

void Catalogues::More(const std::string& id) {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    Board::Slot* const slot = board_->Find(id);
    if (slot == nullptr || !slot->read || slot->read->ended || slot->asking) return;
    slot->asking = true;
    std::thread([board = board_, id, addOn = slot->addOn, catalog = slot->catalog, skip = slot->read->metas.size(), stop = board_->over.get_token()] {
        std::vector<Meta> metas;
        const Failure failure = AskCatalog(addOn, {"catalog", catalog.type, catalog.id, {{"skip", std::to_string(skip)}}}, stop, &metas);
        const std::lock_guard<std::mutex> lock(board->mutex);
        Board::Slot* const there = board->Find(id);
        if (stop.stop_requested() || there == nullptr || !there->read) return;
        there->asking = false;
        // A page that fails ends the catalogue for now: the frames would ask for it on end.
        auto listing = std::make_shared<Listing>(*there->read);
        listing->ended = failure || !Append(listing->metas, std::move(metas));
        there->read = std::move(listing);
        board->Tell();
    }).detach();
}

void Catalogues::Look(const std::string& type, const std::string& id) {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    if (!board_->looked.emplace(TitleOf(type, id), nullptr).second) return;
    board_->unknown.erase(TitleOf(type, id));
    std::thread([board = board_, addOns = board_->addOns, type, id, stop = board_->over.get_token()] {
        auto meta = std::make_shared<Meta>();
        const Failure failure = AskMeta(addOns, type, id, stop, meta.get());
        const std::lock_guard<std::mutex> lock(board->mutex);
        if (failure) board->looked.erase(TitleOf(type, id)), board->unknown.insert(TitleOf(type, id));   // asked again the next time its page is opened
        else board->looked[TitleOf(type, id)] = std::move(meta);
        board->Tell();
    }).detach();
}

bool Catalogues::Unknown(const std::string& type, const std::string& id) const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    return board_->unknown.contains(TitleOf(type, id));
}

std::shared_ptr<const Meta> Catalogues::Looked(const std::string& type, const std::string& id) const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    const auto at = board_->looked.find(TitleOf(type, id));
    return at != board_->looked.end() ? at->second : nullptr;
}

} // namespace Lumen::Photon

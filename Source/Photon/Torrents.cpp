#include "Photon/Torrents.h"

#include "Media/Kinds.h"
#include "Photon/Sparse.h"

#include <Glassier/Platform/Preferences.h>

#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/peer_info.hpp>
#include <libtorrent/posix_disk_io.hpp>
#include <libtorrent/read_resume_data.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/session_params.hpp>
#include <libtorrent/torrent_flags.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/torrent_status.hpp>
#include <libtorrent/write_resume_data.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <sstream>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace Lumen::Photon {

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using Piece = lt::piece_index_t;

constexpr std::int64_t kMegabyte = 1 << 20;
constexpr std::int64_t kAhead = 1024 * kMegabyte;      // asked for ahead of the playing, and no more than a quarter of what is kept
constexpr std::int64_t kNear = 32 * kMegabyte;         // of it, what is asked for before the rest
constexpr int kUrgent = 8;                             // the pieces with a time of their own
constexpr int kEach = 500;                             // milliseconds from one of those to the next
constexpr std::int64_t kStep = 4 * kMegabyte;          // how far the reading goes before the pieces are chosen again
constexpr int kSent = 512 << 10;                       // bytes a second sent to the others at most
constexpr auto kLook = std::chrono::milliseconds(20);  // how often a wait looks again
constexpr auto kSave = std::chrono::seconds(30);       // how often what arrived is written down

const char* const kResume = "Resume";      // what arrived of it, beside its files
const char* const kList = "List.torrent";  // its list of pieces, from a .torrent file
const char* const kSession = "Session";    // the DHT's own, so that it is found again at once

constexpr const char *kDomain = "Lumen", *kChoice = "PlaysTorrents";

std::atomic<bool> plays = false;

std::string Text(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}
fs::path PathOf(const std::string& text) { return std::u8string(text.begin(), text.end()); }

std::vector<char> ReadAll(const fs::path& file) {
    std::ifstream in(LongPath(file), std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Whole, or as it was.
bool WriteAll(const fs::path& file, const std::vector<char>& bytes) {
    fs::path half = file;
    half += ".new";
    {
        std::ofstream out(LongPath(half), std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!out.flush()) return false;
    }
    std::error_code failed;
    fs::rename(LongPath(half), LongPath(file), failed);
    return !failed;
}

// What a torrent is called on the disk: the hash it is asked for by.
std::string IdOf(const lt::info_hash_t& hashes) {
    std::ostringstream id;
    id << (hashes.has_v1() ? hashes.v1 : hashes.get_best());
    return id.str();
}
bool IsId(const std::string& name) { return name.size() == 40 && name.find_first_not_of("0123456789abcdef") == std::string::npos; }

std::uint64_t RoomIn(const fs::path& folder) {
    std::uint64_t room = 0;
    std::error_code failed;
    for (auto at = fs::recursive_directory_iterator(LongPath(folder), failed); !failed && at != fs::recursive_directory_iterator(); at.increment(failed))
        if (std::error_code other; at->is_regular_file(other)) room += RoomOf(at->path());
    return room;
}

struct Kept {
    fs::path folder;
    fs::file_time_type last;
    std::uint64_t room = 0;
};

struct Shop {
    std::mutex mutex;   // held while one is opened or closed, so that the same one is not both; taken before a torrent's
    TorrentRules rules;
    std::unique_ptr<lt::session> session;
    std::map<std::string, std::shared_ptr<OpenTorrent>> open;

    // Under the mutex.
    std::vector<Kept> Closed() const;
    std::uint64_t Most(std::uint64_t kept) const;
    void Trim() const;
    void Begin();
    void End();
};
// It is never destroyed: a film may be closing while the program ends.
Shop& TheShop() {
    static Shop& shop = *new Shop;
    return shop;
}

} // namespace

struct OpenTorrent {
    std::mutex mutex;
    std::string id;
    fs::path folder;
    int users = 0;   // under the shop's
    lt::session* session = nullptr;
    lt::torrent_handle handle;
    std::shared_ptr<const lt::torrent_info> info;   // none until the others told it
    std::int64_t most = 0;
    Clock::time_point saved = Clock::now();
    lt::typed_bitfield<Piece> there;   // those known to have arrived

    struct Reader {
        const TorrentFile* file = nullptr;
        std::int64_t first = 0, end = 0;   // its file, in the torrent's bytes
        std::int64_t at = 0;
    };
    std::vector<Reader> readers;

    int Length() const { return info->piece_length(); }
    Piece At(std::int64_t byte) const { return Piece(static_cast<int>(byte / Length())); }
    std::int64_t Ahead() const { return std::min(kAhead, most / 4); }

    // Under the mutex, all of them.
    void Save(lt::add_torrent_params* now = nullptr);
    void Direct();
    void Drop();
    void Add(lt::add_torrent_params from, lt::error_code* error);
};

namespace {

std::vector<Kept> Shop::Closed() const {
    std::vector<Kept> all;
    if (rules.folder.empty()) return all;
    std::error_code failed;
    for (auto at = fs::directory_iterator(rules.folder, failed); !failed && at != fs::directory_iterator(); at.increment(failed)) {
        const std::string name = Text(at->path().filename());
        if (std::error_code other; !IsId(name) || open.contains(name) || !at->is_directory(other)) continue;
        std::error_code never;
        const fs::file_time_type last = fs::last_write_time(at->path() / kResume, never);
        all.push_back({at->path(), never ? fs::file_time_type::min() : last, RoomIn(at->path())});
    }
    return all;
}

std::uint64_t Shop::Most(std::uint64_t kept) const {
    std::error_code failed;
    const fs::space_info disk = fs::space(rules.folder, failed);
    return failed ? rules.most : std::min(rules.most, (disk.available + kept) / 2);
}

// The oldest go until the films kept fit.
void Shop::Trim() const {
    std::vector<Kept> all = Closed();
    std::uint64_t room = std::accumulate(all.begin(), all.end(), std::uint64_t{0}, [](std::uint64_t sum, const Kept& each) { return sum + each.room; });
    const std::uint64_t most = Most(room);
    std::ranges::sort(all, {}, &Kept::last);
    for (const Kept& each : all) {
        if (room <= most) break;
        std::error_code failed;
        fs::remove_all(LongPath(each.folder), failed);
        room -= each.room;
    }
}

void Shop::Begin() {
    if (session) return;
    lt::session_params params;
    if (const std::vector<char> kept = ReadAll(rules.folder / kSession); rules.abroad && !kept.empty()) {
        try {
            params = lt::read_session_params(kept, lt::session_handle::save_dht_state);
        } catch (const std::exception&) {
            params = {};
        }
    }
    // Written at once and through no mapping: a piece that arrived is read from its file, and a hole can be made in it.
    params.disk_io_constructor = lt::posix_disk_io_constructor;
    lt::settings_pack& with = params.settings;
    with.set_str(lt::settings_pack::listen_interfaces, rules.listen);
    with.set_str(lt::settings_pack::dht_bootstrap_nodes, "dht.libtorrent.org:25401,router.bittorrent.com:6881,dht.transmissionbt.com:6881");
    with.set_bool(lt::settings_pack::enable_dht, rules.abroad);
    // Nothing is told to the network of the house, nor asked of its router.
    with.set_bool(lt::settings_pack::enable_lsd, false);
    with.set_bool(lt::settings_pack::enable_upnp, false);
    with.set_bool(lt::settings_pack::enable_natpmp, false);
    with.set_int(lt::settings_pack::upload_rate_limit, kSent);
    // Between one stretch and the next nothing is wanted, which is no reason to leave those who have the rest.
    with.set_bool(lt::settings_pack::close_redundant_connections, false);
    // What is kept is taken at the word of what was written down: a film of 50 GB is not read whole to be opened.
    with.set_bool(lt::settings_pack::no_recheck_incomplete_resume, true);
    // A film is waited for: one who does not answer is left sooner, and asked again sooner.
    with.set_int(lt::settings_pack::peer_connect_timeout, 5);
    with.set_int(lt::settings_pack::min_reconnect_time, 5);
    with.set_int(lt::settings_pack::stop_tracker_timeout, 1);
    with.set_int(lt::settings_pack::alert_mask, 0);
    session = std::make_unique<lt::session>(std::move(params));
}

void Shop::End() {
    if (rules.abroad) WriteAll(rules.folder / kSession, lt::write_session_params_buf(session->session_state(lt::session_handle::save_dht_state), lt::session_handle::save_dht_state));
    // The trackers are told, which may take a moment.
    std::thread([proxy = session->abort(), session = std::move(session)]() mutable { session.reset(); }).detach();
    session = nullptr;
}

Failure DiskFailure() { return {Fault::Disk, "the disk is full or cannot be written to"}; }

} // namespace

// Added with nothing wanted yet: Direct chooses.
void OpenTorrent::Add(lt::add_torrent_params from, lt::error_code* error) {
    from.save_path = Text(folder);
    // A link that names a file says no other is wanted, and what is not wanted is kept in a file of the library's own.
    from.flags &= ~(lt::torrent_flags::default_dont_download | lt::torrent_flags::paused | lt::torrent_flags::auto_managed | lt::torrent_flags::upload_mode | lt::torrent_flags::seed_mode);
    from.flags |= lt::torrent_flags::sequential_download;
    from.file_priorities.clear(), from.piece_priorities.clear();
    if (from.ti) from.piece_priorities.assign(static_cast<std::size_t>(from.ti->num_pieces()), lt::dont_download);
    handle = session->add_torrent(std::move(from), *error);
}

void OpenTorrent::Save(lt::add_torrent_params* now) {
    if (!info) return;
    lt::add_torrent_params kept = handle.get_resume_data(lt::torrent_handle::save_info_dict);
    WriteAll(folder / kResume, lt::write_resume_data_buf(kept));
    saved = Clock::now();
    if (now != nullptr) *now = std::move(kept);
}

// The pieces ahead of each reader, the nearest first; no other.
void OpenTorrent::Direct() {
    if (handle.status({}).num_pieces * static_cast<std::int64_t>(Length()) > most) Drop();
    if (Clock::now() - saved >= kSave) Save();
    std::vector<lt::download_priority_t> wanted(static_cast<std::size_t>(info->num_pieces()), lt::dont_download);
    std::vector<Piece> urgent;
    for (const Reader& reader : readers) {
        const std::int64_t end = std::min(reader.at + Ahead(), reader.end);
        for (std::int64_t byte = reader.at - reader.at % Length(); byte < end; byte += Length()) {
            const std::int64_t away = byte - reader.at;
            const lt::download_priority_t now = away < kNear ? lt::top_priority : away < 4 * kNear ? lt::default_priority : lt::low_priority;
            lt::download_priority_t& each = wanted[static_cast<std::size_t>(static_cast<int>(At(byte)))];
            each = std::max(each, now);
            if (away < kUrgent * static_cast<std::int64_t>(Length()) && away < kNear) urgent.push_back(At(byte));
        }
    }
    handle.clear_piece_deadlines();
    handle.prioritize_pieces(wanted);
    for (std::size_t i = 0; i < urgent.size(); ++i) handle.set_piece_deadline(urgent[i], static_cast<int>(i) * kEach);
}

// Room is made: what is farthest from the readers goes, down to half of what is kept. A torrent has no way to give back a piece, so it is
// taken out and added again without them; those who shared it are remembered.
void OpenTorrent::Drop() {
    lt::add_torrent_params now;
    Save(&now);
    const int count = std::min(info->num_pieces(), now.have_pieces.size());
    std::vector<std::pair<std::int64_t, Piece>> distant;   // and how far
    std::int64_t room = 0;
    for (int i = 0; i < count; ++i) {
        if (!now.have_pieces[Piece(i)]) continue;
        room += Length();
        const std::int64_t from = static_cast<std::int64_t>(i) * Length(), to = from + Length();
        std::int64_t away = info->total_size() + Length();
        bool held = false;
        for (const Reader& reader : readers) {
            if (to <= reader.first || from >= reader.end) continue;
            // Its ends have the file's index, which a seek reads.
            held = held || (to > reader.at - Ahead() / 4 && from < reader.at + Ahead()) || from <= reader.first || to >= reader.end;
            away = std::min(away, std::abs(from - reader.at));
        }
        if (!held) distant.emplace_back(away, Piece(i));
    }
    std::ranges::sort(distant, std::ranges::greater{});
    std::vector<Piece> gone;
    for (std::size_t i = 0; i < distant.size() && room > most / 2; ++i, room -= Length()) gone.push_back(distant[i].second);
    if (gone.empty()) return;
    for (const Piece each : gone) now.have_pieces.clear_bit(each), there.clear_bit(each);
    now.verified_pieces.clear(), now.unfinished_pieces.clear();
    // What is saved of the others leaves out some that are here now, at times all of them, and then no one is left to ask.
    std::vector<lt::peer_info> others;
    handle.get_peer_info(others);
    for (const lt::peer_info& each : others)
        if (each.flags & lt::peer_info::local_connection) now.peers.push_back(each.ip);
    session->remove_torrent(handle);
    // Written down before they go: what is told to be there always is.
    if (WriteAll(folder / kResume, lt::write_resume_data_buf(now))) {
        for (const Piece each : gone)
            for (const lt::file_slice& part : info->files().map_block(each, 0, info->piece_size(each)))
                if (!info->files().pad_file_at(part.file_index)) Punch(PathOf(info->files().file_path(part.file_index, Text(folder))), part.offset, part.size);
    }
    lt::error_code error;
    Add(std::move(now), &error);
}

bool PlaysTorrents() { return plays; }
void PlayTorrents(bool on) { plays = on; }

void ReadTorrentsChoice() {
    const std::optional<Glassier::Asset::Value> kept = Glassier::Platform::Preferences::CopyValue(kDomain, kChoice);
    plays = kept && kept->kind == Glassier::Asset::Value::Kind::Integer && kept->integer != 0;
}

void ChooseTorrents(bool on) {
    plays = on;
    Glassier::Asset::Value value;
    value.kind = Glassier::Asset::Value::Kind::Integer, value.integer = on ? 1 : 0;
    std::string error;
    if (!Glassier::Platform::Preferences::SetValue(kDomain, kChoice, value, &error)) std::fprintf(stderr, "Lumen: whether torrents are played was not kept: %s\n", error.c_str());
}

void KeepTorrentsIn(TorrentRules rules) {
    Shop& shop = TheShop();
    const std::lock_guard<std::mutex> lock(shop.mutex);
    shop.rules = std::move(rules);
}

std::uint64_t TorrentsKept() {
    Shop& shop = TheShop();
    const std::lock_guard<std::mutex> lock(shop.mutex);
    std::uint64_t room = 0;
    for (const Kept& each : shop.Closed()) room += each.room;
    for (const auto& [id, torrent] : shop.open) room += RoomIn(torrent->folder);
    return room;
}

void ForgetTorrents() {
    Shop& shop = TheShop();
    const std::lock_guard<std::mutex> lock(shop.mutex);
    for (const Kept& each : shop.Closed()) {
        std::error_code failed;
        fs::remove_all(LongPath(each.folder), failed);
    }
}

bool IsMagnet(std::string_view address) {
    constexpr std::string_view kScheme = "magnet:?";
    return std::ranges::equal(address.substr(0, kScheme.size()), kScheme, {}, [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
}

bool IsTorrentFile(const fs::path& file) {
    std::string extension = Text(file.extension());
    std::ranges::transform(extension, extension.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return extension == ".torrent";
}

FilmAddress AddressOf(const Stream& stream) {
    if (stream.kind != Stream::Kind::Torrent) return {stream.address, stream.requestHeaders};
    std::string magnet = "magnet:?xt=urn:btih:" + stream.address;
    // The other kind of source is the DHT, which is asked anyway.
    constexpr std::string_view kTracker = "tracker:";
    for (const std::string& each : stream.trackers)
        if (each.starts_with(kTracker)) magnet += "&tr=" + EncodeComponent(std::string_view(each).substr(kTracker.size()));
    if (stream.fileIndex && *stream.fileIndex >= 0) magnet += "&so=" + std::to_string(*stream.fileIndex);
    return {magnet, {}};
}

std::string MagnetOf(const fs::path& file, std::string* error) {
    const std::vector<char> bytes = ReadAll(file);
    lt::error_code failed;
    const lt::torrent_info info(bytes, failed, lt::from_span);
    if (failed) return *error = "This is not a torrent, or it is damaged.", std::string();
    Shop& shop = TheShop();
    const std::lock_guard<std::mutex> lock(shop.mutex);
    if (PlaysTorrents() && !shop.rules.folder.empty()) {
        const fs::path folder = shop.rules.folder / IdOf(info.info_hashes());
        std::error_code other;
        fs::create_directories(folder, other);
        WriteAll(folder / kList, bytes);
    }
    return lt::make_magnet_uri(info);
}

struct TorrentFile::Source {
    std::ifstream file;
    std::int64_t first = 0;
    std::int64_t chosen = -1;   // where the reading was when the pieces were last chosen, in the torrent's bytes
};

std::unique_ptr<TorrentFile> TorrentFile::Open(const std::string& magnet, std::function<bool()> stopped, Failure* failure) {
    const auto refuse = [&](Fault fault, const char* why) {
        *failure = {fault, why};
        return nullptr;
    };
    *failure = {};
    if (!PlaysTorrents()) return refuse(Fault::TorrentsOff, "torrents are off");
    lt::error_code error;
    lt::add_torrent_params asked = lt::parse_magnet_uri(magnet, error);
    if (error) return refuse(Fault::Unreadable, "this is not a magnet link");
    const auto named = std::ranges::find_if(asked.file_priorities, [](lt::download_priority_t each) { return each != lt::dont_download; });
    const std::optional<int> index = !asked.file_priorities.empty() && named != asked.file_priorities.end() ? std::optional(static_cast<int>(named - asked.file_priorities.begin())) : std::nullopt;

    std::unique_ptr<TorrentFile> film(new TorrentFile());
    film->stopped_ = std::move(stopped);
    {
        Shop& shop = TheShop();
        const std::lock_guard<std::mutex> lock(shop.mutex);
        if (shop.rules.folder.empty()) return refuse(Fault::Disk, "there is no folder for it");
        const std::string id = IdOf(asked.info_hashes);
        std::shared_ptr<OpenTorrent>& torrent = shop.open[id];
        if (!torrent) {
            auto made = std::make_shared<OpenTorrent>();
            made->id = id, made->folder = shop.rules.folder / id;
            std::error_code failed;
            fs::create_directories(made->folder, failed);
            shop.Trim();
            made->most = static_cast<std::int64_t>(shop.Most(RoomIn(made->folder)));
            const std::vector<char> kept = ReadAll(made->folder / kResume);
            lt::error_code unread;
            lt::add_torrent_params from = kept.empty() ? lt::add_torrent_params() : lt::read_resume_data(kept, unread);
            if (!kept.empty() && !unread && from.ti && IdOf(from.info_hashes) == id) {
                for (std::string& each : asked.trackers)
                    if (!std::ranges::contains(from.trackers, each)) from.trackers.push_back(std::move(each)), from.tracker_tiers.resize(from.trackers.size());
                from.peers.insert(from.peers.end(), asked.peers.begin(), asked.peers.end());
            } else {
                // Without word of what arrived, what is there says nothing.
                from = std::move(asked);
                const std::vector<char> list = ReadAll(made->folder / kList);
                lt::error_code wrong;
                auto told = std::make_shared<lt::torrent_info>(list, wrong, lt::from_span);
                if (!list.empty() && !wrong && IdOf(told->info_hashes()) == id) from.ti = std::move(told);
                for (auto at = fs::directory_iterator(made->folder, failed); !failed && at != fs::directory_iterator(); at.increment(failed))
                    if (std::error_code other; at->path().filename() != kList) fs::remove_all(LongPath(at->path()), other);
            }
            shop.Begin();
            made->session = shop.session.get();
            const std::lock_guard<std::mutex> its(made->mutex);
            made->Add(std::move(from), &error);
            if (error) {
                shop.open.erase(id);
                if (shop.open.empty()) shop.End();
                return refuse(Fault::Unreadable, "this torrent cannot be opened");
            }
            torrent = std::move(made);
        }
        ++torrent->users;
        film->torrent_ = torrent;
    }

    OpenTorrent& torrent = *film->torrent_;
    // What is in it, told by those who share it when no file did.
    for (;;) {
        {
            const std::lock_guard<std::mutex> lock(torrent.mutex);
            if (!torrent.info) {
                if (auto info = torrent.handle.torrent_file(); info && info->is_valid()) torrent.info = std::move(info), torrent.there.resize(torrent.info->num_pieces(), false);
            }
            if (torrent.info) break;
        }
        if (film->stopped_()) return nullptr;
        std::this_thread::sleep_for(kLook);
    }
    const std::lock_guard<std::mutex> lock(torrent.mutex);
    const lt::file_storage& files = torrent.info->files();
    std::optional<lt::file_index_t> chosen;
    const auto plays = [&](lt::file_index_t each) { return !files.pad_file_at(each) && KindOf(PathOf(std::string(files.file_name(each)))) != MediaKind::None; };
    if (index && *index < files.num_files() && plays(lt::file_index_t(*index))) chosen = lt::file_index_t(*index);
    for (const lt::file_index_t each : files.file_range())
        if (!index && plays(each) && (!chosen || files.file_size(each) > files.file_size(*chosen))) chosen = each;
    if (!chosen || files.file_size(*chosen) == 0) return refuse(Fault::NoFilm, "there is no film in this torrent");
    const fs::path path = PathOf(files.file_path(*chosen, Text(torrent.folder)));
    film->size_ = files.file_size(*chosen);
    film->name_ = std::string(files.file_name(*chosen));
    film->source_ = std::make_unique<Source>();
    film->source_->first = files.file_offset(*chosen);
    if (!MakeSparse(path, film->size_)) return *failure = DiskFailure(), nullptr;
    // Unbuffered: what is ahead of a read may arrive between it and the next.
    film->source_->file.rdbuf()->pubsetbuf(nullptr, 0);
    film->source_->file.open(LongPath(path), std::ios::binary);
    film->source_->file.rdbuf()->pubsetbuf(nullptr, 0);
    if (!film->source_->file) return *failure = DiskFailure(), nullptr;
    torrent.readers.push_back({film.get(), film->source_->first, film->source_->first + film->size_, film->source_->first});
    return film;
}

TorrentFile::~TorrentFile() {
    if (!torrent_) return;
    source_.reset();
    Shop& shop = TheShop();
    const std::lock_guard<std::mutex> lock(shop.mutex);
    const std::lock_guard<std::mutex> its(torrent_->mutex);
    std::erase_if(torrent_->readers, [this](const OpenTorrent::Reader& each) { return each.file == this; });
    if (--torrent_->users > 0) {
        if (torrent_->info) torrent_->Direct();
        return;
    }
    torrent_->Save();
    shop.session->remove_torrent(torrent_->handle);
    shop.open.erase(torrent_->id);
    if (shop.open.empty()) shop.End();
}

int TorrentFile::Read(std::uint8_t* to, int most, Failure* failure) {
    *failure = {};
    if (at_ < 0 || at_ >= size_ || most <= 0) return 0;
    OpenTorrent& torrent = *torrent_;
    const std::int64_t from = source_->first + at_;
    const Piece piece = torrent.At(from);
    for (bool waited = false;; waited = true) {
        {
            const std::lock_guard<std::mutex> lock(torrent.mutex);
            const bool there = torrent.there[piece] || torrent.handle.have_piece(piece);
            if (there) torrent.there.set_bit(piece);
            // Chosen again when the reading has gone some way, and at once when it is somewhere else or has to wait.
            const std::int64_t gone = from - source_->chosen;
            if (source_->chosen < 0 || gone < 0 || gone >= std::max<std::int64_t>(kStep, torrent.Length()) || (!there && !waited && torrent.At(source_->chosen) != piece)) {
                source_->chosen = from;
                std::ranges::find(torrent.readers, this, &OpenTorrent::Reader::file)->at = from;
                torrent.Direct();
            }
            if (torrent.there[piece]) {
                const std::int64_t end = (static_cast<std::int64_t>(static_cast<int>(piece)) + 1) * torrent.Length();
                const auto count = static_cast<std::streamsize>(std::min({static_cast<std::int64_t>(most), end - from, size_ - at_}));
                source_->file.clear();
                source_->file.seekg(at_);
                source_->file.read(reinterpret_cast<char*>(to), count);
                if (source_->file.gcount() <= 0) return *failure = DiskFailure(), -1;
                at_ += source_->file.gcount();
                return static_cast<int>(source_->file.gcount());
            }
            if (torrent.handle.status({}).errc) {
                // Another try goes on from here.
                torrent.handle.clear_error(), torrent.handle.resume();
                return *failure = DiskFailure(), -1;
            }
        }
        if (stopped_()) return -1;
        std::this_thread::sleep_for(kLook);
    }
}

} // namespace Lumen::Photon

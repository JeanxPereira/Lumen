#include "Photon/Kept.h"

extern "C" {
#include <libavutil/mem.h>
#include <libavutil/sha.h>
}

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace Lumen::Photon {

namespace {

namespace fs = std::filesystem;
using std::chrono::seconds;

constexpr seconds kLeast {600}, kUnsaid {3600}, kMost {7 * 86400};
constexpr const char* kAnswer = ".json";
constexpr const char* kPicture = ".picture";
constexpr FetchLimits kPictureLimits {.time = std::chrono::milliseconds(20000), .bytes = 12u << 20};

std::mutex mutex;
fs::path place;   // under the mutex

std::string Hashed(const std::string& address) {
    const std::unique_ptr<AVSHA, decltype([](AVSHA* sha) { av_free(sha); })> sha(av_sha_alloc());
    std::array<std::uint8_t, 32> digest {};
    av_sha_init(sha.get(), 256);
    av_sha_update(sha.get(), reinterpret_cast<const std::uint8_t*>(address.data()), address.size());
    av_sha_final(sha.get(), digest.data());
    std::string text;
    for (const std::uint8_t byte : digest) text += "0123456789abcdef"[byte >> 4], text += "0123456789abcdef"[byte & 15];
    return text;
}

// Empty when nothing is kept.
fs::path FileOf(const std::string& address, const char* kind) {
    const std::lock_guard<std::mutex> lock(mutex);
    return place.empty() ? fs::path() : place / (Hashed(address) + kind);
}

// Whole or not at all, though two ask for the same at once.
bool Write(const fs::path& file, std::string_view bytes) {
    static std::atomic<unsigned> number {0};
    fs::path part = file;
    part += "." + std::to_string(++number) + ".part";
    {
        std::ofstream stream(part, std::ios::binary);
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!stream) return false;
    }
    std::error_code failed;
    fs::rename(part, file, failed);
    if (failed) fs::remove(part, failed);
    return fs::exists(file, failed);
}

seconds AgeOf(const fs::path& file) {
    std::error_code failed;
    const fs::file_time_type at = fs::last_write_time(file, failed);
    return failed ? kMost : std::chrono::duration_cast<seconds>(fs::file_time_type::clock::now() - at);
}

void Prune(const fs::path& folder, std::uintmax_t most) {
    struct Old {
        fs::file_time_type at;
        std::uintmax_t size;
        fs::path file;
    };
    std::vector<Old> all;
    std::uintmax_t sum = 0;
    std::error_code failed;
    for (fs::directory_iterator at(folder, failed); !failed && at != fs::directory_iterator(); at.increment(failed)) {
        std::error_code unread;
        // Only what is written here: a hash and one of the two endings, or a part a run left behind.
        const std::string name = at->path().filename().string(), kind = at->path().extension().string();
        if (!at->is_regular_file(unread) || name.size() < 64 || name.find_first_not_of("0123456789abcdef") != 64 || (kind != kAnswer && kind != kPicture && kind != ".part")) continue;
        all.push_back({at->last_write_time(unread), at->file_size(unread), at->path()});
        sum += all.back().size;
    }
    if (sum <= most) return;
    std::ranges::sort(all, {}, &Old::at);
    for (const Old& old : all) {
        if (sum <= most / 4 * 3) break;
        if (fs::remove(old.file, failed)) sum -= old.size;
    }
}

} // namespace

void KeepIn(const fs::path& folder, std::uintmax_t most) {
    std::error_code failed;
    if (!folder.empty()) fs::create_directories(folder, failed);
    {
        const std::lock_guard<std::mutex> lock(mutex);
        place = failed ? fs::path() : folder;
    }
    if (!folder.empty() && !failed) std::thread([folder, most] { Prune(folder, most); }).detach();
}

std::optional<KeptAnswer> FindAnswer(const std::string& address) {
    const fs::path file = FileOf(address, kAnswer);
    std::ifstream stream(file, std::ios::binary);
    if (file.empty() || !stream) return std::nullopt;
    KeptAnswer kept;
    kept.body.assign(std::istreambuf_iterator<char>(stream), {});
    kept.age = AgeOf(file), kept.fresh = FreshFor(kept.body);
    return kept;
}

void KeepAnswer(const std::string& address, std::string_view body) {
    if (const fs::path file = FileOf(address, kAnswer); !file.empty()) Write(file, body);
}

seconds FreshFor(std::string_view json) {
    constexpr std::string_view kName = "\"cacheMaxAge\"";
    const std::size_t name = json.rfind(kName);
    const std::size_t at = name == std::string_view::npos ? name : json.find_first_not_of(" \t\r\n:", name + kName.size());
    if (at == std::string_view::npos || json[at] < '0' || json[at] > '9') return kUnsaid;
    std::int64_t number = 0;
    for (std::size_t i = at; i < json.size() && json[i] >= '0' && json[i] <= '9' && number < kMost.count(); ++i) number = number * 10 + (json[i] - '0');
    return std::clamp(seconds(number), kLeast, kMost);
}

bool PictureBytes(std::string_view bytes) {
    return bytes.starts_with("\xFF\xD8\xFF") || bytes.starts_with("\x89PNG\r\n\x1A\n") || (bytes.starts_with("RIFF") && bytes.substr(0, 12).ends_with("WEBP"));
}

fs::path FetchPicture(const std::string& address, std::stop_token stop) {
    const fs::path file = FileOf(address, kPicture);
    std::error_code failed;
    if (file.empty()) return {};
    if (fs::exists(file, failed)) {
        // Used now: it is not the oldest.
        if (AgeOf(file) > std::chrono::hours(24)) fs::last_write_time(file, fs::file_time_type::clock::now(), failed);
        return file;
    }
    std::string bytes;
    if (Fetch(address, std::move(stop), &bytes, kPictureLimits) || !PictureBytes(bytes)) return {};
    return Write(file, bytes) ? file : fs::path();
}

} // namespace Lumen::Photon

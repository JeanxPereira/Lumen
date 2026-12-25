#pragma once

// The add-ons' answers and pictures kept on the disk, so that a page seen before is there at once, and without a network. A file is named by
// the hash of its address, which can hold a key and is written nowhere. Nothing is kept before a folder is chosen.

#include "Photon/Network.h"

#include <chrono>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

namespace Lumen::Photon {

// Before anything is asked. What was not used the longest goes when the folder is past `most` bytes, on a thread of its own.
void KeepIn(const std::filesystem::path& folder, std::uintmax_t most = 300u << 20);

struct KeptAnswer {
    std::string body;
    std::chrono::seconds age {0}, fresh {0};   // since it came, and for how long it holds
};
std::optional<KeptAnswer> FindAnswer(const std::string& address);
void KeepAnswer(const std::string& address, std::string_view body);
// How long an answer says it holds (cacheMaxAge), no less than some minutes and no more than a week; an hour when it does not say.
std::chrono::seconds FreshFor(std::string_view json);

// A picture's file, fetched when it is not there; empty when it cannot be had or is not a JPEG, a PNG or a WebP: FFmpeg, which reads it, would
// take a playlist too, that names other files.
std::filesystem::path FetchPicture(const std::string& address, std::stop_token stop);
bool PictureBytes(std::string_view bytes);

} // namespace Lumen::Photon

#pragma once

// Files with holes, which take of the disk what was written to them alone.

#include <cstdint>
#include <filesystem>

namespace Lumen::Photon {

// The path as the system takes it at any length.
std::filesystem::path LongPath(const std::filesystem::path& file);
// The file made with its folders, or one that is there turned into one, at least `size` long.
bool MakeSparse(const std::filesystem::path& file, std::int64_t size);
// What is there goes, and its room with it.
bool Punch(const std::filesystem::path& file, std::int64_t at, std::int64_t size);
// The room it takes.
std::uint64_t RoomOf(const std::filesystem::path& file);

} // namespace Lumen::Photon

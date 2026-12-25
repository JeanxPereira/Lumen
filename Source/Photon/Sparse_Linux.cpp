#include "Photon/Sparse.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <system_error>

namespace Lumen::Photon {

std::filesystem::path LongPath(const std::filesystem::path& file) { return file; }

bool MakeSparse(const std::filesystem::path& file, std::int64_t size) {
    std::error_code failed;
    std::filesystem::create_directories(file.parent_path(), failed);
    const int made = open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (made < 0) return false;
    struct stat now{};
    const bool whole = fstat(made, &now) == 0 && (now.st_size >= size || ftruncate(made, size) == 0);
    close(made);
    return whole;
}

bool Punch(const std::filesystem::path& file, std::int64_t at, std::int64_t size) {
    const int there = open(file.c_str(), O_RDWR | O_CLOEXEC);
    if (there < 0) return false;
    const bool gone = fallocate(there, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, at, size) == 0;
    close(there);
    return gone;
}

std::uint64_t RoomOf(const std::filesystem::path& file) {
    struct stat now{};
    return stat(file.c_str(), &now) == 0 ? static_cast<std::uint64_t>(now.st_blocks) * 512u : 0;
}

} // namespace Lumen::Photon

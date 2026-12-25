#include "Photon/Sparse.h"

#include <windows.h>
#include <winioctl.h>

#include <string>
#include <system_error>

namespace Lumen::Photon {

namespace {

struct File {
    HANDLE handle;
    File(const std::filesystem::path& file, DWORD how) : handle(CreateFileW(LongPath(file).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, how, FILE_ATTRIBUTE_NORMAL, nullptr)) {}
    ~File() {
        if (*this) CloseHandle(handle);
    }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    explicit operator bool() const { return handle != INVALID_HANDLE_VALUE; }
};

} // namespace

std::filesystem::path LongPath(const std::filesystem::path& file) {
    const std::wstring& name = file.native();
    if (name.starts_with(L"\\\\") || !file.is_absolute()) return file;
    return L"\\\\?\\" + std::filesystem::path(file).make_preferred().native();
}

bool MakeSparse(const std::filesystem::path& file, std::int64_t size) {
    std::error_code failed;
    std::filesystem::create_directories(LongPath(file.parent_path()), failed);
    const File made(file, OPEN_ALWAYS);
    if (!made) return false;
    DWORD given = 0;
    // A disk that has no such files (exFAT) takes the whole of it.
    DeviceIoControl(made.handle, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &given, nullptr);
    LARGE_INTEGER now{}, end{};
    end.QuadPart = size;
    if (GetFileSizeEx(made.handle, &now) && now.QuadPart >= size) return true;
    return SetFilePointerEx(made.handle, end, nullptr, FILE_BEGIN) && SetEndOfFile(made.handle);
}

bool Punch(const std::filesystem::path& file, std::int64_t at, std::int64_t size) {
    const File there(file, OPEN_EXISTING);
    if (!there) return false;
    FILE_ZERO_DATA_INFORMATION hole{};
    hole.FileOffset.QuadPart = at, hole.BeyondFinalZero.QuadPart = at + size;
    DWORD given = 0;
    return DeviceIoControl(there.handle, FSCTL_SET_ZERO_DATA, &hole, sizeof(hole), nullptr, 0, &given, nullptr) != 0;
}

std::uint64_t RoomOf(const std::filesystem::path& file) {
    DWORD high = 0;
    const DWORD low = GetCompressedFileSizeW(LongPath(file).c_str(), &high);
    return low == INVALID_FILE_SIZE && GetLastError() != NO_ERROR ? 0 : (static_cast<std::uint64_t>(high) << 32) | low;
}

} // namespace Lumen::Photon

#include "CommandLine.h"

#include <windows.h>

#include <shellapi.h>

#include <string_view>

namespace Player {

std::optional<std::filesystem::path> FileArgument(int, char**) {
    int count = 0;
    wchar_t** words = CommandLineToArgvW(GetCommandLineW(), &count);
    if (words == nullptr) return std::nullopt;
    std::optional<std::filesystem::path> file;
    for (int i = 1; i < count && !file; ++i)
        if (!std::wstring_view(words[i]).starts_with(L"--")) file = std::filesystem::path(words[i]);
    LocalFree(words);
    return file;
}

} // namespace Player

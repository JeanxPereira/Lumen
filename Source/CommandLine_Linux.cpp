#include "CommandLine.h"

#include <string_view>

namespace Player {

std::optional<std::filesystem::path> FileArgument(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (!std::string_view(argv[i]).starts_with("--")) return std::filesystem::path(argv[i]);
    return std::nullopt;
}

} // namespace Player

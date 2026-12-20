#pragma once

#include <filesystem>
#include <optional>

namespace Player {

// The file the program was started with: the first word of the command line that is not an option. On Windows the words are read as
// the system keeps them, so a name outside the code page survives.
std::optional<std::filesystem::path> FileArgument(int argc, char** argv);

} // namespace Player

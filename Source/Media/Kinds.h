#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace Lumen {

enum class MediaKind { None, Film, Sound };

// What a file is by its extension.
MediaKind KindOf(const std::filesystem::path& file);
// The extensions of all that plays, for the open dialog.
std::vector<std::string> PlayableExtensions();

} // namespace Lumen

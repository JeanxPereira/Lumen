#pragma once

// Lumen's own look for what opens over the film, in place of the system's accent and theme: the selection is white with black content, as
// the controls are white, and tells itself from any film by its lightness. That needs dark menus, whatever the theme. The settings window
// keeps the system's.
#include <Glassier/Components/Menu.h>
#include <Glassier/Types.h>

namespace Lumen {

inline constexpr Glassier::Components::MenuSelection kSelection{{1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
inline constexpr Glassier::Appearance kOverFilm = Glassier::Appearance::Dark;

} // namespace Lumen

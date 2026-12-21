#pragma once

namespace Lumen {

// The calling thread rests for `seconds`, to the millisecond or better (the system's ordinary sleep is coarser on Windows).
void Rest(double seconds);

} // namespace Lumen

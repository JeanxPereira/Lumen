#pragma once

namespace Lumen {

// The calling thread rests for `seconds`, to the millisecond or better (the system's ordinary sleep is coarser on Windows).
void Rest(double seconds);

// The calling thread takes the processor and the disk only when no one else wants them, until it ends.
void KeepBehind();

} // namespace Lumen

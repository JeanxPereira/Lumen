#pragma once

// The decoder's device made from the window's, per platform.

#include "Media/Media.h"

struct AVBufferRef;

namespace Player {

// FFmpeg's hardware device over `device`; null where that is not written or the device has no video decoding.
AVBufferRef* CardContextOn(const CardDevice& device);
// The lock FFmpeg keeps around the device's video context.
void CardLock(AVBufferRef* context, bool lock);

} // namespace Player

#pragma once

// The decoder's device made from the window's, per platform.

#include "Media/Media.h"

#include <future>
#include <memory>

struct AVBufferRef;

namespace Lumen {

// FFmpeg's hardware device over `device`; null where that is not written or the device has no video decoding.
AVBufferRef* CardContextOn(const CardDevice& device);
// The device the windows will share, made on a thread of its own from now on; it lives at least as long as what is returned.
std::future<std::shared_ptr<void>> StartWindowDevice();
// The lock FFmpeg keeps around the device's video context.
void CardLock(AVBufferRef* context, bool lock);

} // namespace Lumen

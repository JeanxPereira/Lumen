#include "Media/Card.h"

namespace Lumen {

// Not written: a picture VA-API decoded is fetched to memory.
AVBufferRef* CardContextOn(const CardDevice&) { return nullptr; }
// Not written: the window makes its own.
std::future<std::shared_ptr<void>> StartWindowDevice() { return {}; }
void CardLock(AVBufferRef*, bool) {}

} // namespace Lumen

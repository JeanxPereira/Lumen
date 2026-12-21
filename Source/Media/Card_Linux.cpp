#include "Media/Card.h"

namespace Lumen {

// Not written: a picture VA-API decoded is fetched to memory.
AVBufferRef* CardContextOn(const CardDevice&) { return nullptr; }
void CardLock(AVBufferRef*, bool) {}

} // namespace Lumen

#include "Pace.h"

#include <chrono>
#include <thread>

namespace Player {

void Rest(double seconds) {
    if (seconds > 0.0) std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
}

} // namespace Player

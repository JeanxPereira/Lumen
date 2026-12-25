#include "Pace.h"

#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <chrono>
#include <thread>

namespace Lumen {

void Rest(double seconds) {
    if (seconds > 0.0) std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
}

// Linux keeps both by the thread, whatever its calls are named.
void KeepBehind() {
    constexpr int kProcess = 1, kIdle = 3 << 13;   // IOPRIO_WHO_PROCESS, the idle class
    setpriority(PRIO_PROCESS, 0, 19);
    syscall(SYS_ioprio_set, kProcess, 0, kIdle);
}

} // namespace Lumen

#include "core/TimerEngine.hpp"

#include "core/Common.hpp"

namespace aegis {

int64_t TimerEngine::remainingSeconds(int64_t expiresAt, int64_t now) {
    if (expiresAt <= 0) return -1;  // permanent
    if (now == 0) now = nowUnix();
    const int64_t left = expiresAt - now;
    return left > 0 ? left : 0;
}

bool TimerEngine::isExpired(int64_t expiresAt, int64_t now) {
    if (expiresAt <= 0) return false;
    if (now == 0) now = nowUnix();
    return expiresAt <= now;
}

std::string TimerEngine::describe(int64_t expiresAt, int64_t now) {
    if (expiresAt <= 0) return "Permanent";
    const int64_t left = remainingSeconds(expiresAt, now);
    if (left <= 0) return "Expired";
    return formatDuration(left) + " left";
}

}  // namespace aegis

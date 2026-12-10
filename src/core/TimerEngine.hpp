#pragma once

#include <cstdint>
#include <string>

namespace aegis {

// Pure time arithmetic for timed blocks. A block with expiresAt == 0 is
// permanent and never expires.
class TimerEngine {
public:
    static int64_t remainingSeconds(int64_t expiresAt, int64_t now = 0);
    static bool isExpired(int64_t expiresAt, int64_t now = 0);
    // "Permanent" or "01:23:45 left"
    static std::string describe(int64_t expiresAt, int64_t now = 0);
};

}  // namespace aegis

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace aegis {

inline constexpr const char* kAppName = "AegisGuard";
inline constexpr const char* kVersion = "1.0.0";

inline constexpr const char* kDefaultSocketPath = "/run/aegisguard/aegisguard.sock";
inline constexpr const char* kDefaultStateDir = "/var/lib/aegisguard";
inline constexpr const char* kDefaultHostsPath = "/etc/hosts";
inline constexpr const char* kDefaultBlocklistPath =
    "/usr/share/aegisguard/blocklists/adult_domains.txt";

// Markers delimiting the section AegisGuard owns inside /etc/hosts.
inline constexpr const char* kBlockStart = "# >>> AEGISGUARD_BLOCK_START <<<";
inline constexpr const char* kBlockEnd = "# >>> AEGISGUARD_BLOCK_END <<<";

std::string trim(const std::string& s);
std::string toLower(std::string s);
std::vector<std::string> split(const std::string& s, char sep);
std::vector<std::string> splitLines(const std::string& s);
std::string join(const std::vector<std::string>& v, const std::string& sep);

int64_t nowUnix();

// "01:23:45" (hours are not capped at 24)
std::string formatDuration(int64_t seconds);
// Accepts "4h", "30m", "2d", "1h30m", "permanent", "0" or a plain number (seconds).
bool parseDuration(const std::string& text, int64_t& outSeconds);

// Cleans user input like "https://www.Example.com/path" into "example.com".
// Returns an empty string when the input is not a valid domain.
std::string normalizeDomain(const std::string& input);

void logMsg(const std::string& msg);

}  // namespace aegis

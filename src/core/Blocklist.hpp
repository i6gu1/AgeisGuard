#pragma once

#include <string>
#include <vector>

namespace aegis {

// Parsed contents of the bundled adult_domains.txt blocklist.
struct Blocklist {
    std::vector<std::string> adultHosts;       // "0.0.0.0 example.com"
    std::vector<std::string> safeSearchHosts;  // "216.239.38.120 www.google.com"
};

bool loadBlocklist(const std::string& path, Blocklist& out, std::string& err);

// "youtube.com" -> {"youtube.com", "www.youtube.com", "m.youtube.com"}
std::vector<std::string> domainVariants(const std::string& base);

}  // namespace aegis

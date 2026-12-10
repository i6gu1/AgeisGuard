#include "core/Blocklist.hpp"

#include "core/Common.hpp"

#include <fstream>
#include <sstream>

namespace aegis {

bool loadBlocklist(const std::string& path, Blocklist& out, std::string& err) {
    std::ifstream in(path);
    if (!in) {
        err = "cannot open blocklist: " + path;
        return false;
    }
    out.adultHosts.clear();
    out.safeSearchHosts.clear();
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        std::istringstream ss(t);
        std::string ip;
        std::string host;
        if (!(ss >> ip >> host)) continue;
        if (ip == "0.0.0.0") {
            out.adultHosts.push_back("0.0.0.0 " + host);
        } else {
            out.safeSearchHosts.push_back(ip + " " + host);
        }
    }
    return true;
}

std::vector<std::string> domainVariants(const std::string& base) {
    std::string b = base;
    if (b.rfind("www.", 0) == 0) b = b.substr(4);
    return {b, "www." + b, "m." + b};
}

}  // namespace aegis

#pragma once

#include <string>
#include <vector>

namespace aegis {

// Linux-specific network plumbing: DNS cache flushing and the optional
// nftables enforcement that blocks DNS-over-HTTPS endpoints.
class LinuxNetwork {
public:
    static void flushDns();

    static bool nftAvailable();
    // Applies (atomically, via one `nft -f`) a table that drops DoH/DoT
    // traffic to well-known public resolvers.
    static bool applyDohBlock(std::string& err);
    static bool removeDohBlock(std::string& err);
    static bool dohBlockActive();

private:
    static int run(const std::string& program, const std::vector<std::string>& args);
};

}  // namespace aegis

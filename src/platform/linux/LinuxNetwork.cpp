#include "platform/linux/LinuxNetwork.hpp"

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace aegis {

namespace {

// Well-known DoH/DoT resolvers. Only TCP/443 and TCP/853 are dropped so plain
// DNS (UDP/TCP 53) keeps working even when the user relies on these servers.
const char* const kDohIps[] = {
    "8.8.8.8",        "8.8.4.4",        "1.1.1.1",        "1.0.0.1",
    "9.9.9.9",        "149.112.112.112", "208.67.222.222", "208.67.220.220",
    "94.140.14.14",   "94.140.15.15",   "45.90.28.0",     "45.90.30.0",
};

bool programExists(const std::string& name) {
    const std::string inBin = "/usr/bin/" + name;
    if (::access(inBin.c_str(), X_OK) == 0) return true;
    const std::string inSbin = "/usr/sbin/" + name;
    return ::access(inSbin.c_str(), X_OK) == 0;
}

}  // namespace

int LinuxNetwork::run(const std::string& program, const std::vector<std::string>& args) {
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(program.c_str()));
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);

    const pid_t pid = ::fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        // Silence stdout; keep stderr so real errors land in the journal.
        const int devnull = ::open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDOUT_FILENO);
            ::close(devnull);
        }
        ::execvp(program.c_str(), argv.data());
        ::_exit(127);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        // retry on EINTR
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return -1;
}

void LinuxNetwork::flushDns() {
    if (programExists("resolvectl")) {
        if (run("resolvectl", {"flush-caches"}) == 0) return;
    }
    if (programExists("systemd-resolve")) {
        if (run("systemd-resolve", {"--flush-caches"}) == 0) return;
    }
    if (programExists("nscd")) run("nscd", {"-i", "hosts"});
}

bool LinuxNetwork::nftAvailable() { return programExists("nft"); }

bool LinuxNetwork::applyDohBlock(std::string& err) {
    if (!nftAvailable()) {
        err = "nft is not installed";
        return false;
    }
    // One atomic ruleset. `destroy` does not fail when the table is absent.
    std::string script = "destroy table inet aegisguard\n";
    script += "table inet aegisguard {\n";
    script += "  chain output {\n";
    script += "    type filter hook output priority 0; policy accept;\n";
    for (const char* ip : kDohIps) {
        script += std::string("    ip daddr ") + ip + " tcp dport { 443, 853 } drop\n";
    }
    script += "  }\n";
    script += "}\n";

    const std::string path = "/run/aegisguard-doh.nft";
    {
        std::ofstream out(path, std::ios::trunc);
        if (!out) {
            err = "cannot write " + path;
            return false;
        }
        out << script;
    }
    if (run("nft", {"-f", path}) != 0) {
        err = "nft failed to apply the DoH block rules";
        return false;
    }
    return true;
}

bool LinuxNetwork::removeDohBlock(std::string& err) {
    if (!nftAvailable()) return true;
    // `destroy` also succeeds when the table does not exist.
    const std::string path = "/run/aegisguard-doh.nft";
    {
        std::ofstream out(path, std::ios::trunc);
        if (!out) return true;
        out << "destroy table inet aegisguard\n";
    }
    if (run("nft", {"-f", path}) != 0) {
        err = "nft failed to remove the DoH block rules";
        return false;
    }
    return true;
}

bool LinuxNetwork::dohBlockActive() {
    if (!nftAvailable()) return false;
    return run("nft", {"list", "table", "inet", "aegisguard"}) == 0;
}

}  // namespace aegis

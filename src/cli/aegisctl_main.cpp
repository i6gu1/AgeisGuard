#include "core/Common.hpp"
#include "core/Ipc.hpp"
#include "core/TimerEngine.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace aegis;

namespace {

std::string gSocket = kDefaultSocketPath;

int usage() {
    std::printf(
        "aegisctl - control the AegisGuard daemon\n\n"
        "Usage:\n"
        "  aegisctl status\n"
        "  aegisctl list\n"
        "  aegisctl block <domain> [--for 4h|permanent]\n"
        "  aegisctl unblock <domain> [--force]\n"
        "  aegisctl adult <on|off>\n"
        "  aegisctl safesearch <on|off>\n"
        "  aegisctl firewall <on|off>\n"
        "  aegisctl reapply\n"
        "  aegisctl cleanup [--force] --yes\n");
    return 1;
}

bool runCommand(const Request& req) {
    std::string err;
    const Response resp = sendRequest(gSocket, req, err);
    if (!err.empty()) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return false;
    }
    if (!resp.ok) {
        std::fprintf(stderr, "daemon: %s\n", resp.message.c_str());
        return false;
    }
    if (!resp.message.empty()) std::printf("%s\n", resp.message.c_str());
    for (const auto& [k, v] : resp.fields) std::printf("%-16s %s\n", (k + ":").c_str(), v.c_str());
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (const char* env = std::getenv("AEGISGUARD_SOCKET")) gSocket = env;
    if (argc < 2) return usage();
    const std::string cmd = argv[1];

    if (cmd == "status") {
        return runCommand({"STATUS", {}}) ? 0 : 1;
    }
    if (cmd == "list") {
        std::string err;
        const Response resp = sendRequest(gSocket, {"LIST", {}}, err);
        if (!err.empty()) {
            std::fprintf(stderr, "error: %s\n", err.c_str());
            return 1;
        }
        int count = 0;
        for (const auto& [k, v] : resp.fields) {
            if (k != "block") continue;
            const auto parts = split(v, '|');
            if (parts.size() < 5) continue;
            const std::string domain = parts[0];
            const std::string mode = parts[1];
            const int64_t expires = std::stoll(parts[2]);
            const std::string desc =
                mode == "permanent" ? "permanent" : TimerEngine::describe(expires);
            std::printf("%-30s %-10s %s\n", domain.c_str(), mode.c_str(), desc.c_str());
            ++count;
        }
        if (count == 0) std::printf("no active blocks\n");
        return 0;
    }
    if (cmd == "block") {
        if (argc < 3) return usage();
        int64_t seconds = 0;
        std::string durText = "permanent";
        for (int i = 3; i < argc; ++i) {
            if (std::string(argv[i]) == "--for" && i + 1 < argc) durText = argv[++i];
        }
        if (!parseDuration(durText, seconds)) {
            std::fprintf(stderr, "invalid duration: %s\n", durText.c_str());
            return 1;
        }
        return runCommand({"BLOCK", {argv[2], std::to_string(seconds)}}) ? 0 : 1;
    }
    if (cmd == "unblock") {
        if (argc < 3) return usage();
        Request req{"UNBLOCK", {argv[2]}};
        for (int i = 3; i < argc; ++i) {
            if (std::string(argv[i]) == "--force") req.args.push_back("force");
        }
        return runCommand(req) ? 0 : 1;
    }
    if (cmd == "adult" || cmd == "safesearch" || cmd == "firewall") {
        if (argc < 3) return usage();
        const std::string key = cmd == "adult" ? "adult_filter" : cmd;
        return runCommand({"SET", {key, argv[2]}}) ? 0 : 1;
    }
    if (cmd == "reapply") return runCommand({"REAPPLY", {}}) ? 0 : 1;
    if (cmd == "cleanup") {
        bool yes = false;
        Request req{"CLEANUP", {}};
        for (int i = 2; i < argc; ++i) {
            const std::string a = argv[i];
            if (a == "--force") req.args.push_back("force");
            if (a == "--yes") yes = true;
        }
        if (!yes) {
            std::fprintf(stderr, "cleanup removes every block; pass --yes to confirm\n");
            return 1;
        }
        return runCommand(req) ? 0 : 1;
    }
    return usage();
}

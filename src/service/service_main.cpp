#include "core/Blocklist.hpp"
#include "core/Common.hpp"
#include "core/Database.hpp"
#include "core/HostsManager.hpp"
#include "core/Ipc.hpp"
#include "core/TimerEngine.hpp"
#include "platform/linux/LinuxNetwork.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <grp.h>
#include <memory>
#include <poll.h>
#include <set>
#include <string>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

namespace {

using namespace aegis;

struct Config {
    std::string socketPath = kDefaultSocketPath;
    std::string stateDir = kDefaultStateDir;
    std::string hostsPath = kDefaultHostsPath;
    std::string blocklistPath = kDefaultBlocklistPath;
    bool foreground = false;
};

class Daemon {
public:
    bool init(const Config& cfg, std::string& err) {
        cfg_ = cfg;
        if (::mkdir(cfg_.stateDir.c_str(), 0755) != 0 && errno != EEXIST) {
            err = "cannot create state dir: " + std::string(std::strerror(errno));
            return false;
        }
        if (!db_.open(cfg_.stateDir + "/aegisguard.db", err)) return false;

        hosts_ = std::make_unique<HostsManager>(cfg_.hostsPath);
        adultFilter_ = db_.getSetting("adult_filter", "off") == "on";
        safeSearch_ = db_.getSetting("safesearch", "off") == "on";
        firewallEnforce_ = db_.getSetting("firewall_enforce", "off") == "on";

        std::string ignored;
        if (firewallEnforce_) dohActive_ = LinuxNetwork::applyDohBlock(ignored);

        if (!setupSocket(err)) return false;

        // Re-apply state after a reboot: hosts changes persist anyway, this
        // keeps the daemon's in-memory expectation in sync.
        applyHosts();
        logMsg("daemon ready on " + cfg_.socketPath);
        return true;
    }

    int run() {
        sigset_t mask;
        sigemptyset(&mask);
        sigaddset(&mask, SIGTERM);
        sigaddset(&mask, SIGINT);
        sigprocmask(SIG_BLOCK, &mask, nullptr);
        const int sfd = signalfd(-1, &mask, SFD_CLOEXEC);

        int64_t lastTamperCheck = 0;
        bool running = true;
        while (running) {
            pollfd fds[2];
            fds[0] = {listenFd_, POLLIN, 0};
            fds[1] = {sfd, POLLIN, 0};
            const int pr = ::poll(fds, 2, 1000);
            if (pr < 0 && errno != EINTR) break;
            if (pr > 0 && (fds[1].revents & POLLIN)) running = false;
            if (pr > 0 && (fds[0].revents & POLLIN)) handleConnection();

            const int64_t now = nowUnix();
            // Expire timed blocks.
            auto expired = db_.removeExpired(now);
            if (!expired.empty()) {
                for (const auto& b : expired) logMsg("timer expired for " + b.domain);
                db_.logEvent("timer_expired", std::to_string(expired.size()) + " block(s)");
                applyHosts();
            }
            // Tamper protection: restore the managed hosts section if
            // something edited it behind our back.
            if (now != lastTamperCheck && now % 3 == 0) {
                lastTamperCheck = now;
                if (hosts_->currentSection() != expected_) {
                    logMsg("hosts file was modified - restoring AegisGuard section");
                    db_.logEvent("tamper_restored", cfg_.hostsPath);
                    applyHosts();
                }
            }
        }
        ::close(sfd);
        if (listenFd_ >= 0) {
            ::close(listenFd_);
            ::unlink(cfg_.socketPath.c_str());
        }
        db_.close();
        return 0;
    }

private:
    bool setupSocket(std::string& err) {
        const size_t slash = cfg_.socketPath.find_last_of('/');
        if (slash != std::string::npos) {
            const std::string dir = cfg_.socketPath.substr(0, slash);
            ::mkdir(dir.c_str(), 0755);
        }
        ::unlink(cfg_.socketPath.c_str());
        listenFd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (listenFd_ < 0) {
            err = std::strerror(errno);
            return false;
        }
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::strncpy(addr.sun_path, cfg_.socketPath.c_str(), sizeof(addr.sun_path) - 1);
        if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
            err = "bind failed: " + std::string(std::strerror(errno));
            return false;
        }
        ::chmod(cfg_.socketPath.c_str(), 0660);
        std::string groupName = "aegisguard";
        {
            std::ifstream conf("/etc/aegisguard/daemon.conf");
            std::string line;
            while (std::getline(conf, line)) {
                const std::string t = trim(line);
                if (t.rfind("socket_group=", 0) == 0) groupName = t.substr(13);
            }
        }
        if (group* g = ::getgrnam(groupName.c_str())) {
            if (::chown(cfg_.socketPath.c_str(), 0, g->gr_gid) != 0) {
                logMsg("warning: cannot chown socket to group " + groupName);
            }
        }
        if (::listen(listenFd_, 16) != 0) {
            err = "listen failed";
            return false;
        }
        return true;
    }

    void handleConnection() {
        const int fd = ::accept4(listenFd_, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) return;
        std::string buf;
        std::string line;
        if (readLine(fd, line, buf, 3000)) {
            Request req;
            if (decodeRequestLine(line, req)) {
                const Response resp = handle(req);
                writeAll(fd, encodeResponse(resp));
            }
        }
        ::close(fd);
    }

    Response handle(const Request& req) {
        Response r;
        const int64_t now = nowUnix();
        if (req.cmd == "PING") {
            r.ok = true;
            r.message = "pong";
        } else if (req.cmd == "VERSION") {
            r.ok = true;
            r.add("version", kVersion);
        } else if (req.cmd == "STATUS") {
            r.ok = true;
            r.add("adult_filter", adultFilter_ ? "on" : "off");
            r.add("safesearch", safeSearch_ ? "on" : "off");
            r.add("firewall", firewallEnforce_ ? "on" : "off");
            r.add("firewall_active", dohActive_ ? "yes" : "no");
            r.add("blocks", std::to_string(db_.listBlocks().size()));
            r.add("hosts_section", hosts_->hasSection() ? "yes" : "no");
            r.add("hosts_path", cfg_.hostsPath);
            r.add("version", kVersion);
        } else if (req.cmd == "LIST") {
            r.ok = true;
            for (const auto& b : db_.listBlocks()) {
                r.add("block",
                      b.domain + "|" + b.mode + "|" + std::to_string(b.expiresAt) + "|" +
                          std::to_string(b.createdAt) + "|" +
                          std::to_string(TimerEngine::remainingSeconds(b.expiresAt, now)));
            }
        } else if (req.cmd == "BLOCK") {
            handleBlock(req, r);
        } else if (req.cmd == "UNBLOCK") {
            handleUnblock(req, r);
        } else if (req.cmd == "SET") {
            handleSet(req, r);
        } else if (req.cmd == "REAPPLY") {
            applyHosts();
            r.ok = true;
            r.message = "hosts file re-applied";
        } else if (req.cmd == "CLEANUP") {
            handleCleanup(req, r);
        } else if (req.cmd == "SHUTDOWN") {
            r.ok = true;
            r.message = "shutting down";
        } else {
            r.ok = false;
            r.message = "unknown command: " + req.cmd;
        }
        return r;
    }

    void handleBlock(const Request& req, Response& r) {
        if (req.args.size() < 2) {
            r.ok = false;
            r.message = "usage: BLOCK <domain> <seconds>";
            return;
        }
        const std::string domain = normalizeDomain(req.args[0]);
        if (domain.empty()) {
            r.ok = false;
            r.message = "invalid domain";
            return;
        }
        int64_t seconds = 0;
        try {
            seconds = std::stoll(req.args[1]);
        } catch (...) {
            seconds = -1;
        }
        if (seconds < 0) {
            r.ok = false;
            r.message = "invalid duration";
            return;
        }
        BlockInfo existing;
        const bool exists = db_.getBlock(domain, existing);
        const int64_t now = nowUnix();
        std::string mode;
        int64_t expires = 0;
        if (seconds == 0 || (exists && existing.mode == "permanent")) {
            mode = "permanent";
        } else if (exists) {
            mode = "timed";
            expires = std::max(existing.expiresAt, now + seconds);
        } else {
            mode = "timed";
            expires = now + seconds;
        }
        std::string err;
        if (!db_.upsertBlock(domain, mode, expires, err)) {
            r.ok = false;
            r.message = "database error: " + err;
            return;
        }
        db_.logEvent("block", domain + " " + mode);
        applyHosts();
        r.ok = true;
        r.message = "blocked " + domain;
        r.add("domain", domain);
        r.add("mode", mode);
        r.add("expires_at", std::to_string(expires));
    }

    void handleUnblock(const Request& req, Response& r) {
        if (req.args.empty()) {
            r.ok = false;
            r.message = "usage: UNBLOCK <domain>";
            return;
        }
        const std::string domain = normalizeDomain(req.args[0]);
        BlockInfo b;
        const int64_t now = nowUnix();
        if (!db_.getBlock(domain, b)) {
            r.ok = false;
            r.message = "domain is not blocked";
            return;
        }
        const bool force = req.args.size() > 1 && req.args[1] == "force";
        if (b.isLocked(now) && !force) {
            r.ok = false;
            r.message = "locked by active timer (" + TimerEngine::describe(b.expiresAt, now) + ")";
            return;
        }
        std::string err;
        if (!db_.removeBlock(domain, err)) {
            r.ok = false;
            r.message = "database error: " + err;
            return;
        }
        db_.logEvent("unblock", domain);
        applyHosts();
        r.ok = true;
        r.message = "unblocked " + domain;
    }

    void handleSet(const Request& req, Response& r) {
        if (req.args.size() < 2) {
            r.ok = false;
            r.message = "usage: SET <key> <on|off>";
            return;
        }
        const std::string key = req.args[0];
        const bool on = req.args[1] == "on" || req.args[1] == "1" || req.args[1] == "true";
        std::string err;
        if (key == "adult_filter") {
            adultFilter_ = on;
            db_.setSetting("adult_filter", on ? "on" : "off");
        } else if (key == "safesearch") {
            safeSearch_ = on;
            db_.setSetting("safesearch", on ? "on" : "off");
        } else if (key == "firewall") {
            if (on) {
                if (!LinuxNetwork::applyDohBlock(err)) {
                    r.ok = false;
                    r.message = "cannot enable firewall enforcement: " + err;
                    return;
                }
                dohActive_ = true;
            } else {
                LinuxNetwork::removeDohBlock(err);
                dohActive_ = false;
            }
            firewallEnforce_ = on;
            db_.setSetting("firewall_enforce", on ? "on" : "off");
        } else {
            r.ok = false;
            r.message = "unknown setting: " + key;
            return;
        }
        db_.logEvent("setting", key + "=" + (on ? "on" : "off"));
        applyHosts();
        r.ok = true;
        r.message = key + " " + (on ? "enabled" : "disabled");
    }

    void handleCleanup(const Request& req, Response& r) {
        const int64_t now = nowUnix();
        const bool force = std::find(req.args.begin(), req.args.end(), "force") != req.args.end();
        if (!force) {
            for (const auto& b : db_.listBlocks()) {
                if (b.isLocked(now)) {
                    r.ok = false;
                    r.message = "active timers are still running (" + b.domain + "); use force";
                    return;
                }
            }
        }
        db_.clearBlocks();
        db_.setSetting("adult_filter", "off");
        db_.setSetting("safesearch", "off");
        db_.setSetting("firewall_enforce", "off");
        adultFilter_ = safeSearch_ = firewallEnforce_ = false;
        std::string err;
        LinuxNetwork::removeDohBlock(err);
        dohActive_ = false;
        db_.logEvent("cleanup", force ? "forced" : "normal");
        applyHosts();
        r.ok = true;
        r.message = "all AegisGuard blocks removed";
    }

    void applyHosts() {
        std::vector<std::string> lines;
        std::set<std::string> seen;
        auto add = [&](const std::string& l) {
            if (seen.insert(l).second) lines.push_back(l);
        };

        if (adultFilter_ || safeSearch_) {
            Blocklist bl;
            std::string err;
            if (loadBlocklist(cfg_.blocklistPath, bl, err)) {
                if (safeSearch_) {
                    for (const auto& e : bl.safeSearchHosts) {
                        add(e);
                        // The SafeSearch VIPs are IPv4-only. Null-route the
                        // AAAA record too, otherwise dual-stack browsers
                        // reach the real (unsafe) search over IPv6.
                        const auto sp = e.find(' ');
                        if (sp != std::string::npos) add("::1 " + e.substr(sp + 1));
                    }
                }
                if (adultFilter_) {
                    for (const auto& e : bl.adultHosts) {
                        add(e);
                        // Null-route IPv6 as well: without an AAAA entry a
                        // dual-stack browser resolves the real address via
                        // DNS and silently bypasses the hosts block.
                        const auto sp = e.find(' ');
                        if (sp != std::string::npos) add("::1 " + e.substr(sp + 1));
                    }
                }
                // Firefox canary domain: tells Firefox to keep the OS
                // resolver instead of switching to DoH.
                add("0.0.0.0 use-application-dns.net");
            } else {
                logMsg("warning: " + err);
            }
        }

        const int64_t now = nowUnix();
        for (const auto& b : db_.listBlocks()) {
            if (b.mode == "timed" && b.expiresAt > 0 && b.expiresAt <= now) continue;
            for (const auto& v : domainVariants(b.domain)) {
                add("0.0.0.0 " + v);
                add("::1 " + v);
            }
        }

        std::string err;
        if (!hosts_->writeSection(lines, err)) {
            logMsg("error writing hosts file: " + err);
            return;
        }
        LinuxNetwork::flushDns();
        expected_ = lines;
    }

    Config cfg_;
    Database db_;
    std::unique_ptr<HostsManager> hosts_;
    int listenFd_ = -1;
    std::vector<std::string> expected_;
    bool adultFilter_ = false;
    bool safeSearch_ = false;
    bool firewallEnforce_ = false;
    bool dohActive_ = false;
};

Config parseArgs(int argc, char** argv) {
    Config cfg;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&](std::string& out) {
            if (i + 1 < argc) out = argv[++i];
        };
        if (a == "--socket") next(cfg.socketPath);
        else if (a == "--state-dir") next(cfg.stateDir);
        else if (a == "--hosts") next(cfg.hostsPath);
        else if (a == "--blocklist") next(cfg.blocklistPath);
        else if (a == "--foreground" || a == "-f") cfg.foreground = true;
        else if (a == "--help" || a == "-h") {
            std::printf(
                "aegisguardd - AegisGuard background daemon\n"
                "  --socket <path>     Unix socket (default %s)\n"
                "  --state-dir <dir>   State directory (default %s)\n"
                "  --hosts <path>      hosts file (default %s)\n"
                "  --blocklist <path>  blocklist file\n"
                "  --foreground        stay in foreground\n",
                kDefaultSocketPath, kDefaultStateDir, kDefaultHostsPath);
            std::exit(0);
        }
    }
    return cfg;
}

}  // namespace

int main(int argc, char** argv) {
    const Config cfg = parseArgs(argc, argv);
    Daemon daemon;
    std::string err;
    if (!daemon.init(cfg, err)) {
        logMsg("fatal: " + err);
        return 1;
    }
    return daemon.run();
}

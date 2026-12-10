#include "core/Ipc.hpp"

#include <cerrno>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace aegis {

std::string Response::get(const std::string& key, const std::string& def) const {
    for (const auto& [k, v] : fields) {
        if (k == key) return v;
    }
    return def;
}

std::string encodeRequest(const Request& r) {
    std::string out = r.cmd;
    for (const auto& a : r.args) {
        out += ' ';
        out += a;
    }
    out += '\n';
    return out;
}

bool decodeRequestLine(const std::string& line, Request& out) {
    const std::string t = line;
    out.cmd.clear();
    out.args.clear();
    size_t i = 0;
    while (i < t.size() && t[i] != ' ') ++i;
    out.cmd = t.substr(0, i);
    while (i < t.size()) {
        while (i < t.size() && t[i] == ' ') ++i;
        size_t j = i;
        while (j < t.size() && t[j] != ' ') ++j;
        if (j > i) out.args.push_back(t.substr(i, j - i));
        i = j;
    }
    return !out.cmd.empty();
}

std::string encodeResponse(const Response& r) {
    std::string out = r.ok ? "OK" : "ERR";
    if (!r.message.empty()) {
        out += ' ';
        out += r.message;
    }
    out += '\n';
    for (const auto& [k, v] : r.fields) {
        out += k;
        out += '=';
        out += v;
        out += '\n';
    }
    out += "END\n";
    return out;
}

bool decodeResponse(const std::string& payload, Response& out) {
    out = Response{};
    const auto lines = [&payload]() {
        std::vector<std::string> v;
        std::string cur;
        for (char c : payload) {
            if (c == '\n') {
                v.push_back(cur);
                cur.clear();
            } else {
                cur.push_back(c);
            }
        }
        return v;
    }();
    bool first = true;
    for (const auto& line : lines) {
        if (first) {
            first = false;
            if (line.rfind("OK", 0) == 0) {
                out.ok = true;
                if (line.size() > 3) out.message = line.substr(3);
            } else if (line.rfind("ERR", 0) == 0) {
                out.ok = false;
                if (line.size() > 4) out.message = line.substr(4);
            } else {
                return false;
            }
            continue;
        }
        if (line == "END") return true;
        const size_t eq = line.find('=');
        if (eq != std::string::npos) out.fields.emplace_back(line.substr(0, eq), line.substr(eq + 1));
    }
    return true;
}

bool writeAll(int fd, const std::string& data) {
    size_t off = 0;
    while (off < data.size()) {
        const ssize_t n = ::send(fd, data.data() + off, data.size() - off, MSG_NOSIGNAL);
        if (n <= 0) {
            if (errno == EINTR) continue;
            return false;
        }
        off += static_cast<size_t>(n);
    }
    return true;
}

bool readLine(int fd, std::string& line, std::string& buffer, int timeoutMs) {
    line.clear();
    for (;;) {
        const size_t nl = buffer.find('\n');
        if (nl != std::string::npos) {
            line = buffer.substr(0, nl);
            buffer.erase(0, nl + 1);
            return true;
        }
        pollfd pfd{fd, POLLIN, 0};
        const int pr = ::poll(&pfd, 1, timeoutMs);
        if (pr <= 0) return false;
        char tmp[4096];
        const ssize_t n = ::recv(fd, tmp, sizeof tmp, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        buffer.append(tmp, static_cast<size_t>(n));
    }
}

Response sendRequest(const std::string& socketPath, const Request& req, std::string& err) {
    Response resp;
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        err = std::strerror(errno);
        return resp;
    }
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, socketPath.c_str(), sizeof(addr.sun_path) - 1);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
        err = std::string("cannot connect to daemon: ") + std::strerror(errno);
        ::close(fd);
        return resp;
    }
    if (!writeAll(fd, encodeRequest(req))) {
        err = "failed to send request";
        ::close(fd);
        return resp;
    }
    std::string buffer;
    std::string line;
    std::string payload;
    bool done = false;
    while (readLine(fd, line, buffer, 5000)) {
        payload += line;
        payload += '\n';
        if (line == "END") {
            done = true;
            break;
        }
    }
    ::close(fd);
    if (!done || !decodeResponse(payload, resp)) {
        err = "invalid response from daemon";
        resp = Response{};
        return resp;
    }
    return resp;
}

}  // namespace aegis

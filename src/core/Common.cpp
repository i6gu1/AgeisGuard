#include "core/Common.hpp"

#include <cctype>
#include <cstdio>
#include <ctime>
#include <sstream>

namespace aegis {

std::string trim(const std::string& s) {
    size_t b = 0;
    size_t e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string toLower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream stream(s);
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(line);
    }
    return out;
}

std::string join(const std::vector<std::string>& v, const std::string& sep) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) out += sep;
        out += v[i];
    }
    return out;
}

int64_t nowUnix() { return static_cast<int64_t>(std::time(nullptr)); }

std::string formatDuration(int64_t seconds) {
    if (seconds < 0) seconds = 0;
    const int64_t h = seconds / 3600;
    const int64_t m = (seconds % 3600) / 60;
    const int64_t s = seconds % 60;
    char buf[48];
    std::snprintf(buf, sizeof buf, "%02lld:%02lld:%02lld", static_cast<long long>(h),
                  static_cast<long long>(m), static_cast<long long>(s));
    return buf;
}

bool parseDuration(const std::string& text, int64_t& outSeconds) {
    const std::string s = toLower(trim(text));
    if (s.empty()) return false;
    if (s == "permanent" || s == "forever" || s == "0") {
        outSeconds = 0;
        return true;
    }
    int64_t total = 0;
    size_t i = 0;
    bool any = false;
    while (i < s.size()) {
        size_t j = i;
        while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) ++j;
        if (j == i) return false;
        const int64_t n = std::stoll(s.substr(i, j - i));
        i = j;
        int64_t mult = 1;
        if (i < s.size()) {
            switch (s[i]) {
                case 's': mult = 1; break;
                case 'm': mult = 60; break;
                case 'h': mult = 3600; break;
                case 'd': mult = 86400; break;
                case 'w': mult = 604800; break;
                default: return false;
            }
            ++i;
        }
        total += n * mult;
        any = true;
    }
    outSeconds = total;
    return any;
}

std::string normalizeDomain(const std::string& input) {
    std::string s = trim(input);
    if (s.empty()) return "";
    size_t pos = s.find("://");
    if (pos != std::string::npos) s = s.substr(pos + 3);
    pos = s.find_first_of("/?#");
    if (pos != std::string::npos) s = s.substr(0, pos);
    pos = s.find('@');
    if (pos != std::string::npos) s = s.substr(pos + 1);
    if (!s.empty() && s.front() != '[') {
        pos = s.find(':');
        if (pos != std::string::npos) s = s.substr(0, pos);
    }
    s = toLower(s);
    while (!s.empty() && s.back() == '.') s.pop_back();
    if (s.rfind("www.", 0) == 0) s = s.substr(4);
    if (s.size() < 4 || s.find('.') == std::string::npos) return "";
    for (char c : s) {
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-')) return "";
    }
    return s;
}

void logMsg(const std::string& msg) {
    std::fprintf(stderr, "[aegisguard] %s\n", msg.c_str());
    std::fflush(stderr);
}

}  // namespace aegis

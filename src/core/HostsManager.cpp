#include "core/HostsManager.hpp"

#include "core/Common.hpp"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace aegis {

HostsManager::HostsManager(std::string path) : path_(std::move(path)) {}

bool HostsManager::readFile(std::string& content) const {
    std::ifstream in(path_, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    content = ss.str();
    return true;
}

bool HostsManager::writeFileAtomic(const std::string& content, std::string& err) const {
    struct stat st {};
    const bool haveStat = ::stat(path_.c_str(), &st) == 0;
    const mode_t mode = haveStat ? (st.st_mode & 07777) : 0644;

    std::string tmp = path_ + ".aegisguard.tmp";
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
    if (fd < 0) {
        err = std::string("cannot create temp file: ") + std::strerror(errno);
        return false;
    }
    size_t off = 0;
    while (off < content.size()) {
        const ssize_t n = ::write(fd, content.data() + off, content.size() - off);
        if (n <= 0) {
            err = std::string("write failed: ") + std::strerror(errno);
            ::close(fd);
            ::unlink(tmp.c_str());
            return false;
        }
        off += static_cast<size_t>(n);
    }
    if (::fchmod(fd, mode) != 0 || ::fsync(fd) != 0) {
        err = std::string("fchmod/fsync failed: ") + std::strerror(errno);
        ::close(fd);
        ::unlink(tmp.c_str());
        return false;
    }
    ::close(fd);
    if (::rename(tmp.c_str(), path_.c_str()) != 0) {
        err = std::string("rename failed: ") + std::strerror(errno);
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
}

void HostsManager::backupOnce() const {
    const std::string backup = path_ + ".aegisguard.bak";
    if (::access(backup.c_str(), F_OK) == 0) return;
    std::string content;
    if (readFile(content)) {
        std::ofstream out(backup, std::ios::binary);
        if (out) out << content;
    }
}

bool HostsManager::writeSection(const std::vector<std::string>& lines, std::string& err) {
    std::string content;
    if (!readFile(content)) {
        err = "cannot read " + path_;
        return false;
    }
    backupOnce();

    std::vector<std::string> fileLines = splitLines(content);
    const bool hadTrailingNewline = !content.empty() && content.back() == '\n';

    size_t startIdx = fileLines.size();
    size_t endIdx = fileLines.size();
    for (size_t i = 0; i < fileLines.size(); ++i) {
        if (trim(fileLines[i]) == kBlockStart) startIdx = i;
        if (trim(fileLines[i]) == kBlockEnd) {
            endIdx = i;
            break;
        }
    }

    std::vector<std::string> out;
    if (startIdx < fileLines.size() && endIdx < fileLines.size() && endIdx >= startIdx) {
        out.insert(out.end(), fileLines.begin(), fileLines.begin() + static_cast<long>(startIdx));
        out.insert(out.end(), fileLines.begin() + static_cast<long>(endIdx) + 1, fileLines.end());
    } else if (startIdx < fileLines.size() && endIdx == fileLines.size()) {
        // Broken section: keep everything before the stray start marker.
        out.insert(out.end(), fileLines.begin(), fileLines.begin() + static_cast<long>(startIdx));
    } else {
        out = fileLines;
    }

    // Drop trailing empty lines, then re-add the section at the end.
    while (!out.empty() && trim(out.back()).empty()) out.pop_back();

    if (!lines.empty()) {
        out.push_back(kBlockStart);
        out.push_back("# Managed by AegisGuard - do not edit this section manually");
        for (const auto& l : lines) out.push_back(l);
        out.push_back(kBlockEnd);
    }

    std::string newContent = join(out, "\n");
    if (!out.empty() || hadTrailingNewline) newContent += "\n";

    if (newContent == content) return true;
    if (!writeFileAtomic(newContent, err)) return false;
    return true;
}

std::vector<std::string> HostsManager::currentSection() const {
    std::vector<std::string> result;
    std::string content;
    if (!readFile(content)) return result;
    const auto lines = splitLines(content);
    bool inside = false;
    for (const auto& line : lines) {
        const std::string t = trim(line);
        if (t == kBlockStart) {
            inside = true;
            continue;
        }
        if (t == kBlockEnd) break;
        if (inside && !t.empty() && t[0] != '#') result.push_back(t);
    }
    return result;
}

bool HostsManager::hasSection() const {
    std::string content;
    if (!readFile(content)) return false;
    return content.find(kBlockStart) != std::string::npos;
}

}  // namespace aegis

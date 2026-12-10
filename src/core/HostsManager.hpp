#pragma once

#include <string>
#include <vector>

namespace aegis {

// Owns the AegisGuard section inside the system hosts file. Everything outside
// the markers is left untouched.
class HostsManager {
public:
    explicit HostsManager(std::string path);

    const std::string& path() const { return path_; }

    // Replaces (or creates) the managed section with the given hosts lines
    // ("0.0.0.0 example.com"). An empty list removes the section entirely.
    bool writeSection(const std::vector<std::string>& lines, std::string& err);

    // Reads the lines currently between the markers (empty when absent).
    std::vector<std::string> currentSection() const;

    bool hasSection() const;

private:
    bool readFile(std::string& content) const;
    bool writeFileAtomic(const std::string& content, std::string& err) const;
    void backupOnce() const;

    std::string path_;
};

}  // namespace aegis

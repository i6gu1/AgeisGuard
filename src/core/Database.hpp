#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct sqlite3;

namespace aegis {

struct BlockInfo {
    std::string domain;
    std::string mode;  // "permanent" | "timed"
    int64_t expiresAt = 0;
    int64_t createdAt = 0;

    bool isLocked(int64_t now) const {
        return mode == "timed" && expiresAt > now;
    }
};

// Thin RAII wrapper around SQLite used by the daemon only (runs as root).
class Database {
public:
    Database() = default;
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    bool open(const std::string& path, std::string& err);
    void close();
    bool isOpen() const { return db_ != nullptr; }

    bool upsertBlock(const std::string& domain, const std::string& mode, int64_t expiresAt,
                     std::string& err);
    bool removeBlock(const std::string& domain, std::string& err);
    bool getBlock(const std::string& domain, BlockInfo& out) const;
    std::vector<BlockInfo> listBlocks() const;
    std::vector<BlockInfo> removeExpired(int64_t now);
    bool clearBlocks();

    std::string getSetting(const std::string& key, const std::string& def = "") const;
    bool setSetting(const std::string& key, const std::string& value);

    bool logEvent(const std::string& type, const std::string& detail);

private:
    bool exec(const std::string& sql, std::string& err) const;
    sqlite3* db_ = nullptr;
};

}  // namespace aegis

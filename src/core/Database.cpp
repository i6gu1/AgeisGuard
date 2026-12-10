#include "core/Database.hpp"

#include "core/Common.hpp"

#include <sqlite3.h>

namespace aegis {

namespace {

bool bindText(sqlite3_stmt* st, int idx, const std::string& v) {
    return sqlite3_bind_text(st, idx, v.c_str(), static_cast<int>(v.size()),
                             SQLITE_TRANSIENT) == SQLITE_OK;
}

std::string columnText(sqlite3_stmt* st, int idx) {
    const unsigned char* p = sqlite3_column_text(st, idx);
    return p ? reinterpret_cast<const char*>(p) : "";
}

BlockInfo rowToBlock(sqlite3_stmt* st) {
    BlockInfo b;
    b.domain = columnText(st, 0);
    b.mode = columnText(st, 1);
    b.expiresAt = sqlite3_column_int64(st, 2);
    b.createdAt = sqlite3_column_int64(st, 3);
    return b;
}

}  // namespace

Database::~Database() { close(); }

bool Database::open(const std::string& path, std::string& err) {
    close();
    if (sqlite3_open_v2(path.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) !=
        SQLITE_OK) {
        err = db_ ? sqlite3_errmsg(db_) : "cannot open database";
        sqlite3_close(db_);
        db_ = nullptr;
        return false;
    }
    sqlite3_busy_timeout(db_, 3000);
    const std::string schema =
        "PRAGMA journal_mode=WAL;"
        "CREATE TABLE IF NOT EXISTS blocked_domains("
        " domain TEXT PRIMARY KEY,"
        " mode TEXT NOT NULL DEFAULT 'permanent',"
        " expires_at INTEGER NOT NULL DEFAULT 0,"
        " created_at INTEGER NOT NULL DEFAULT 0);"
        "CREATE TABLE IF NOT EXISTS settings("
        " key TEXT PRIMARY KEY, value TEXT NOT NULL);"
        "CREATE TABLE IF NOT EXISTS events("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " ts INTEGER NOT NULL, type TEXT NOT NULL, detail TEXT);";
    return exec(schema, err);
}

void Database::close() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool Database::exec(const std::string& sql, std::string& err) const {
    char* msg = nullptr;
    if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &msg) != SQLITE_OK) {
        err = msg ? msg : "sqlite error";
        if (msg) sqlite3_free(msg);
        return false;
    }
    return true;
}

bool Database::upsertBlock(const std::string& domain, const std::string& mode, int64_t expiresAt,
                           std::string& err) {
    sqlite3_stmt* st = nullptr;
    const char* sql =
        "INSERT INTO blocked_domains(domain, mode, expires_at, created_at) VALUES(?,?,?,?)"
        " ON CONFLICT(domain) DO UPDATE SET mode=excluded.mode, expires_at=excluded.expires_at;";
    if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) {
        err = sqlite3_errmsg(db_);
        return false;
    }
    bindText(st, 1, domain);
    bindText(st, 2, mode);
    sqlite3_bind_int64(st, 3, expiresAt);
    sqlite3_bind_int64(st, 4, nowUnix());
    const bool ok = sqlite3_step(st) == SQLITE_DONE;
    if (!ok) err = sqlite3_errmsg(db_);
    sqlite3_finalize(st);
    return ok;
}

bool Database::removeBlock(const std::string& domain, std::string& err) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "DELETE FROM blocked_domains WHERE domain=?", -1, &st, nullptr) !=
        SQLITE_OK) {
        err = sqlite3_errmsg(db_);
        return false;
    }
    bindText(st, 1, domain);
    const bool ok = sqlite3_step(st) == SQLITE_DONE;
    if (!ok) err = sqlite3_errmsg(db_);
    sqlite3_finalize(st);
    return ok;
}

bool Database::getBlock(const std::string& domain, BlockInfo& out) const {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(
            db_, "SELECT domain, mode, expires_at, created_at FROM blocked_domains WHERE domain=?",
            -1, &st, nullptr) != SQLITE_OK) {
        return false;
    }
    bindText(st, 1, domain);
    const bool found = sqlite3_step(st) == SQLITE_ROW;
    if (found) out = rowToBlock(st);
    sqlite3_finalize(st);
    return found;
}

std::vector<BlockInfo> Database::listBlocks() const {
    std::vector<BlockInfo> out;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_,
                          "SELECT domain, mode, expires_at, created_at FROM blocked_domains"
                          " ORDER BY created_at ASC",
                          -1, &st, nullptr) != SQLITE_OK) {
        return out;
    }
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(rowToBlock(st));
    sqlite3_finalize(st);
    return out;
}

std::vector<BlockInfo> Database::removeExpired(int64_t now) {
    std::vector<BlockInfo> removed;
    for (const auto& b : listBlocks()) {
        if (b.mode == "timed" && b.expiresAt > 0 && b.expiresAt <= now) removed.push_back(b);
    }
    std::string err;
    for (const auto& b : removed) removeBlock(b.domain, err);
    return removed;
}

bool Database::clearBlocks() {
    std::string err;
    return exec("DELETE FROM blocked_domains;", err);
}

std::string Database::getSetting(const std::string& key, const std::string& def) const {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT value FROM settings WHERE key=?", -1, &st, nullptr) !=
        SQLITE_OK) {
        return def;
    }
    bindText(st, 1, key);
    std::string out = def;
    if (sqlite3_step(st) == SQLITE_ROW) out = columnText(st, 0);
    sqlite3_finalize(st);
    return out;
}

bool Database::setSetting(const std::string& key, const std::string& value) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_,
                          "INSERT INTO settings(key, value) VALUES(?,?)"
                          " ON CONFLICT(key) DO UPDATE SET value=excluded.value;",
                          -1, &st, nullptr) != SQLITE_OK) {
        return false;
    }
    bindText(st, 1, key);
    bindText(st, 2, value);
    const bool ok = sqlite3_step(st) == SQLITE_DONE;
    sqlite3_finalize(st);
    return ok;
}

bool Database::logEvent(const std::string& type, const std::string& detail) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "INSERT INTO events(ts, type, detail) VALUES(?,?,?)", -1, &st,
                          nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int64(st, 1, nowUnix());
    bindText(st, 2, type);
    bindText(st, 3, detail);
    const bool ok = sqlite3_step(st) == SQLITE_DONE;
    sqlite3_finalize(st);
    return ok;
}

}  // namespace aegis

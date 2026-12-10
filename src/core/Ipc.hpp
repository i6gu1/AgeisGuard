#pragma once

#include <string>
#include <utility>
#include <vector>

namespace aegis {

struct Request {
    std::string cmd;
    std::vector<std::string> args;
};

struct Response {
    bool ok = false;
    std::string message;
    std::vector<std::pair<std::string, std::string>> fields;

    void add(const std::string& key, const std::string& value) { fields.emplace_back(key, value); }
    std::string get(const std::string& key, const std::string& def = "") const;
};

// ---- wire format ----
// Request:  "CMD arg1 arg2\n"
// Response: "OK <message>\n" | "ERR <message>\n" followed by "key=value\n"
//           lines and a final "END\n".
std::string encodeRequest(const Request& r);
bool decodeRequestLine(const std::string& line, Request& out);

std::string encodeResponse(const Response& r);
bool decodeResponse(const std::string& payload, Response& out);

// ---- socket helpers ----
bool writeAll(int fd, const std::string& data);
// Reads one '\n'-terminated line, keeping leftovers in `buffer`.
bool readLine(int fd, std::string& line, std::string& buffer, int timeoutMs = 5000);

// Client side: connects to the daemon and performs a full request/response
// round-trip. Returns a Response with ok=false on transport errors.
Response sendRequest(const std::string& socketPath, const Request& req, std::string& err);

}  // namespace aegis

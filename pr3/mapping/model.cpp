#include "model.h"
#include "protocol.h"
#include <chrono>
#include <cstdio>
#include <ctime>

std::string status_to_str(uint8_t c) {
    switch (c) {
        case STATUS_QUEUED:    return "queued";
        case STATUS_RUNNING:   return "running";
        case STATUS_COMPLETED: return "completed";
        case STATUS_FAILED:    return "failed";
        case STATUS_CANCELLED: return "cancelled";
        default:               return "unknown";
    }
}
uint8_t status_from_str(const std::string& s) {
    if (s == "queued")    return STATUS_QUEUED;
    if (s == "running")   return STATUS_RUNNING;
    if (s == "completed") return STATUS_COMPLETED;
    if (s == "failed")    return STATUS_FAILED;
    if (s == "cancelled") return STATUS_CANCELLED;
    return 0;
}
uint64_t now_unix_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}
std::string unix_ms_to_rfc3339(uint64_t ms) {
    time_t sec = static_cast<time_t>(ms / 1000);
    uint32_t msec = static_cast<uint32_t>(ms % 1000);
    struct tm tmv{};
    gmtime_r(&sec, &tmv);
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d.%03uZ",
                  tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                  tmv.tm_hour, tmv.tm_min, tmv.tm_sec, msec);
    return buf;
}
bool parse_job_bytes(const std::vector<uint8_t>& b, size_t& off, nlohmann::json& j) {
    if (off + 2 > b.size()) return false;
    std::string id   = read_short_string(b, off);
    std::string type = read_short_string(b, off);
    std::string pl   = read_long_string(b, off);
    if (off + 2 + 16 + 2 > b.size()) return false;
    uint8_t  pr = b[off++];
    uint8_t  st = b[off++];
    uint64_t cr = read_u64(b, off);
    uint64_t up = read_u64(b, off);
    std::string err = read_short_string(b, off);

    j = nlohmann::json::object();
    j["id"] = id; j["type"] = type; j["payload"] = pl;
    j["priority"] = pr; j["status"] = status_to_str(st);
    j["created_at"] = unix_ms_to_rfc3339(cr);
    j["updated_at"] = unix_ms_to_rfc3339(up);
    j["error"] = err.empty() ? nlohmann::json(nullptr) : nlohmann::json(err);
    return true;
}
nlohmann::json job_bytes_to_json(const std::vector<uint8_t>& body, bool id_only) {
    size_t off = 0;
    if (id_only) { nlohmann::json j; j["id"] = read_short_string(body, off); return j; }
    nlohmann::json j; parse_job_bytes(body, off, j); return j;
}

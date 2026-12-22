#include "config.h"
#include <fstream>
#include <cstdlib>

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    size_t b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
// Файл токенов (пустые строки и #-комментарии игнорируются, пробелы обрезаются)
std::vector<std::string> load_tokens(const std::string& path) {
    std::vector<std::string> out; std::ifstream f(path); std::string l;
    while (std::getline(f, l)) {
        std::string t = trim(l);
        if (t.empty() || t[0] == '#') continue;
        out.push_back(t);
    }
    return out;
}
// Служебный токен (либо путь к файлу, либо "env:VAR")
std::string load_secret(const std::string& v) {
    if (v.empty()) return "";
    if (v.rfind("env:", 0) == 0) {
        const char* e = std::getenv(v.substr(4).c_str());
        return e ? std::string(e) : "";
    }
    std::ifstream f(v); std::string l; std::getline(f, l); return trim(l);
}
Config parse_config(int argc, char* argv[]) {
    Config c;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto nx = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--listen") { auto v = nx(); auto p = v.find(':'); c.listen_addr = v.substr(0,p); c.listen_port = std::stoi(v.substr(p+1)); }
        else if (a == "--api-token-file") c.api_token_file = nx();
        else if (a == "--backend") { auto v = nx(); auto p = v.find(':'); c.backend_host = v.substr(0,p); c.backend_port = std::stoi(v.substr(p+1)); }
        else if (a == "--backend-token") c.backend_token = nx();
        else if (a == "--min-conns") c.min_conns = std::stoi(nx());
        else if (a == "--max-conns") c.max_conns = std::stoi(nx());
        else if (a == "--acquire-timeout-ms") c.acquire_timeout_ms = std::stoi(nx());
        else if (a == "--connect-timeout-ms") c.connect_timeout_ms = std::stoi(nx());
        else if (a == "--io-timeout-ms") c.io_timeout_ms = std::stoi(nx());
        else if (a == "--idle-timeout-ms") c.idle_timeout_ms = std::stoi(nx());
        else if (a == "--wait-queue-limit") c.wait_queue_limit = std::stoi(nx());
        else if (a == "--max-body") c.max_request_body = std::stoi(nx());
        else if (a == "--log-level") c.log_level = nx();
        else if (a == "--shutdown-timeout-ms") c.shutdown_timeout_ms = std::stoi(nx());
        else if (a == "--server-pagination") c.server_pagination = true;
        else if (a == "--no-cache") c.use_cache = false;
        else if (a == "--cache-ttl-ms") c.cache_ttl_ms = std::stoi(nx());
        else if (a == "--rate-limit-rps") c.rate_limit_rps = std::stoi(nx());
        else if (a == "--no-idempotency") c.idempotency = false;
    }
    return c;
}

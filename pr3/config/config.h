#pragma once
#include <string>
#include <vector>

struct Config {
    std::string listen_addr = "127.0.0.1";
    int listen_port = 8080;
    std::string api_token_file;            // клиентские Bearer-токены
    std::string backend_host = "127.0.0.1";
    int backend_port = 9000;
    std::string backend_token;             // путь к файлу или "env:VAR"
    int min_conns = 2, max_conns = 8;
    int acquire_timeout_ms = 2000, connect_timeout_ms = 1000;
    int io_timeout_ms = 2000, idle_timeout_ms = 60000, health_interval_ms = 10000;
    int wait_queue_limit = 64;
    int max_request_body = 1024 * 1024;    // 1 МиБ (п.2)
    std::string log_level = "info";
    int shutdown_timeout_ms = 5000;
    // доп. задания
    bool server_pagination = false;
    bool use_cache = true;
    int cache_ttl_ms = 5000;
    int rate_limit_rps = 0;
    bool idempotency = true;
};

Config parse_config(int argc, char* argv[]);
std::vector<std::string> load_tokens(const std::string& path);
std::string load_secret(const std::string& file_or_env);

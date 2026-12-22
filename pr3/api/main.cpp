#include <iostream>
#include <atomic>
#include <csignal>
#include <thread>
#include <chrono>

#include "config/config.h"
#include "auth/auth.h"
#include "pool/tcp_pool.h"
#include "backend/backend_client.h"
#include "handlers.h"

static std::atomic<bool> g_stop{false};
static std::atomic<bool> g_reload{false};

static void on_signal(int sig) {
    if (sig == SIGHUP) {
        g_reload = true;
    } else {
        g_stop = true;
    }
}

int main(int argc, char* argv[]) {
    Config cfg = parse_config(argc, argv);

    if (cfg.api_token_file.empty()) {
        std::cerr << "Error: --api-token-file is required\n";
        return 1;
    }

    std::string backend_token = load_secret(cfg.backend_token);
    if (backend_token.empty()) {
        std::cerr << "Error: backend token is empty\n";
        return 1;
    }

    Auth auth(cfg.api_token_file, cfg.rate_limit_rps);
    if (!auth.reload()) {
        std::cerr << "Error: API token file is empty or unreadable\n";
        return 1;
    }

    PoolConfig pc;
    pc.min_conns = cfg.min_conns;
    pc.max_conns = cfg.max_conns;
    pc.acquire_timeout_ms = cfg.acquire_timeout_ms;
    pc.connect_timeout_ms = cfg.connect_timeout_ms;
    pc.io_timeout_ms = cfg.io_timeout_ms;
    pc.idle_timeout_ms = cfg.idle_timeout_ms;
    pc.health_interval_ms = cfg.health_interval_ms;
    pc.wait_queue_limit = cfg.wait_queue_limit;

    TcpPool pool(cfg.backend_host, cfg.backend_port, backend_token, pc);
    BackendClient backend(pool);

    httplib::Server srv;
    srv.set_payload_max_length(cfg.max_request_body);
    register_routes(srv, cfg, auth, backend, pool);

    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    std::signal(SIGHUP, on_signal);

    std::thread control([&] {
        while (!g_stop) {
            if (g_reload) {
                g_reload = false;
                auth.reload();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        srv.stop();
    });

    std::cout << "Web API listening on "
              << cfg.listen_addr << ":" << cfg.listen_port << "\n";

    srv.listen(cfg.listen_addr, cfg.listen_port);

    pool.shutdown();

    control.join();
    return 0;
}

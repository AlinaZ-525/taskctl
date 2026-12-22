#include "handlers.h"
#include "mapping/model.h"
#include "errors.h"
#include <nlohmann/json.hpp>
#include <random>
#include <sstream>
#include <unordered_map>
#include <mutex>

using json = nlohmann::json;

static std::string gen_rid() {
    std::random_device rd;
    std::mt19937_64 g(rd());
    std::ostringstream o;
    o << std::hex << g();
    return o.str().substr(0, 16);
}

static void common_headers(httplib::Response& res, const std::string& rid) {
    res.set_header("X-Request-ID", rid);
    res.set_header("Content-Type", "application/json; charset=utf-8");
}

static void send_err(httplib::Response& res, const ApiError& e, const std::string& rid) {
    res.status = e.http_status;
    common_headers(res, rid);
    res.body = make_error_json(e, rid).dump();
    if (e.http_status == 401) {
        res.set_header("WWW-Authenticate", "Bearer");
    }
    if (e.code == "backend_pool_exhausted") {
        res.set_header("Retry-After", "1");
    }
    if (e.http_status == 405) {
        res.set_header("Allow", "GET, POST");
    }
}

static bool req_auth(const httplib::Request& req,
                     httplib::Response& res,
                     Auth& auth,
                     const std::string& rid,
                     std::string* tok = nullptr) {
    auto h = req.get_header_value("Authorization");
    std::string t;
    auto r = auth.check(h, &t);
    if (r == AuthResult::OK) {
        if (tok) *tok = t;
        return true;
    }
    if (r == AuthResult::RATE_LIMITED) {
        send_err(res, err_rate_limited(), rid);
    } else {
        send_err(res, err_unauthorized(), rid);
    }
    return false;
}

static ApiError map_be(const BackendResult& r) {
    if (r.pool_exhausted) return err_pool_exhausted();
    if (r.timeout) return err_backend_timeout();
    if (r.protocol_error) return err_backend_protocol();
    if (r.not_found) return err_not_found();
    if (r.invalid_transition) return err_invalid_transition();
    return err_backend_unavailable();
}

struct CacheEntry {
    json value;
    std::chrono::steady_clock::time_point exp;
};

static std::unordered_map<std::string, CacheEntry> g_cache;
static std::mutex g_cache_mu;

static bool cache_get(const std::string& k, json& out) {
    std::lock_guard<std::mutex> lk(g_cache_mu);
    auto it = g_cache.find(k);
    if (it == g_cache.end()) return false;
    if (it->second.exp < std::chrono::steady_clock::now()) {
        g_cache.erase(it);
        return false;
    }
    out = it->second.value;
    return true;
}

static void cache_put(const std::string& k, const json& v, int ttl) {
    if (ttl <= 0) return;
    std::lock_guard<std::mutex> lk(g_cache_mu);
    g_cache[k] = {v, std::chrono::steady_clock::now() + std::chrono::milliseconds(ttl)};
}

static std::unordered_map<std::string, json> g_idem;
static std::mutex g_idem_mu;

void register_routes(httplib::Server& srv,
                     const Config& cfg,
                     Auth& auth,
                     BackendClient& backend,
                     TcpPool& pool) {

    srv.Get("/health/live", [](const httplib::Request&, httplib::Response& res) {
        res.status = 200;
        res.set_header("Content-Type", "application/json; charset=utf-8");
        res.body = R"({"status":"ok"})";
    });

    srv.Get("/health/ready", [&](const httplib::Request&, httplib::Response& res) {
        bool ok = pool.ready_check(500);
        res.status = ok ? 200 : 503;
        res.set_header("Content-Type", "application/json; charset=utf-8");
        res.body = ok ? R"({"status":"ready"})" : R"({"status":"not_ready"})";
    });

    srv.Post("/api/v1/tasks", [&](const httplib::Request& req, httplib::Response& res) {
        std::string rid = req.get_header_value("X-Request-ID");
        if (rid.empty()) rid = gen_rid();
        std::string tok;
        if (!req_auth(req, res, auth, rid, &tok)) return;

        std::string idem = req.get_header_value("Idempotency-Key");
        if (cfg.idempotency && !idem.empty()) {
            std::lock_guard<std::mutex> lk(g_idem_mu);
            auto it = g_idem.find(idem);
            if (it != g_idem.end()) {
                res.status = 201;
                common_headers(res, rid);
                res.body = it->second.dump();
                return;
            }
        }

        if (req.get_header_value("Content-Type").rfind("application/json", 0) != 0) {
            return send_err(res, err_unsupported_media(), rid);
        }

        json body;
        try {
            body = json::parse(req.body);
        } catch (...) {
            return send_err(res, err_invalid_json(), rid);
        }

        if (!body.is_object()) {
            return send_err(res, err_validation("body must be object"), rid);
        }

        for (auto& [k, v] : body.items()) {
            if (k != "type" && k != "payload" && k != "priority") {
                return send_err(res, err_validation("unknown field: " + k), rid);
            }
        }

        if (!body.contains("type") || !body["type"].is_string() ||
            body["type"].get<std::string>().empty() ||
            body["type"].get<std::string>().size() > 64) {
            return send_err(res, err_validation("type 1..64"), rid);
        }

        if (!body.contains("payload") || !body["payload"].is_string()) {
            return send_err(res, err_validation("payload must be string"), rid);
        }

        if (!body.contains("priority") || !body["priority"].is_number_integer() ||
            body["priority"].get<int>() < 0 || body["priority"].get<int>() > 100) {
            return send_err(res, err_validation("priority 0..100 integer"), rid);
        }

        std::vector<uint8_t> tp;
        write_short_string(tp, body["type"]);
        tp.push_back((uint8_t)body["priority"].get<int>());
        write_long_string(tp, body["payload"]);

        auto r = backend.call(CMD_CREATE, tp, 0);
        if (!r.ok) return send_err(res, map_be(r), rid);

        size_t off = 0;
        std::string id = read_short_string(r.payload, off);
        json out{{"id", id}};

        if (cfg.idempotency && !idem.empty()) {
            std::lock_guard<std::mutex> lk(g_idem_mu);
            g_idem[idem] = out;
        }

        res.status = 201;
        common_headers(res, rid);
        res.set_header("Location", "/api/v1/tasks/" + id);
        res.body = out.dump();
    });

    srv.Get(R"(/api/v1/tasks/([^/]+))", [&](const httplib::Request& req, httplib::Response& res) {
        std::string rid = req.get_header_value("X-Request-ID");
        if (rid.empty()) rid = gen_rid();
        if (!req_auth(req, res, auth, rid)) return;

        std::string id = req.matches[1];
        if (id.empty() || id.size() > 128) {
            return send_err(res, err_validation("invalid id"), rid);
        }

        json cached;
        if (cfg.use_cache && cache_get("task:" + id, cached)) {
            res.status = 200;
            common_headers(res, rid);
            res.body = cached.dump();
            return;
        }

        std::vector<uint8_t> tp;
        write_short_string(tp, id);
        auto r = backend.call(CMD_GET, tp, 0);
        if (!r.ok) return send_err(res, map_be(r), rid);

        json j = job_bytes_to_json(r.payload);
        if (cfg.use_cache) cache_put("task:" + id, j, cfg.cache_ttl_ms);

        res.status = 200;
        common_headers(res, rid);
        res.body = j.dump();
    });

    srv.Get("/api/v1/tasks", [&](const httplib::Request& req, httplib::Response& res) {
        std::string rid = req.get_header_value("X-Request-ID");
        if (rid.empty()) rid = gen_rid();
        if (!req_auth(req, res, auth, rid)) return;

        for (auto& [k, v] : req.params) {
            if (k != "status" && k != "limit" && k != "offset") {
                return send_err(res, err_validation("unknown query param: " + k), rid);
            }
        }

        int limit = 50, offset = 0;
        try {
            if (req.has_param("limit")) limit = std::stoi(req.get_param_value("limit"));
            if (req.has_param("offset")) offset = std::stoi(req.get_param_value("offset"));
        } catch (...) {
            return send_err(res, err_validation("invalid pagination"), rid);
        }

        if (limit < 1 || limit > 200 || offset < 0) {
            return send_err(res, err_validation("limit 1..200, offset>=0"), rid);
        }

        std::string st = req.get_param_value("status");
        if (!st.empty() && status_from_str(st) == 0) {
            return send_err(res, err_validation("invalid status"), rid);
        }

        std::vector<uint8_t> tp;
        tp.push_back(st.empty() ? 0 : 1);
        if (!st.empty()) tp.push_back(status_from_str(st));

        BackendResult r = cfg.server_pagination
            ? backend.call_paginated(CMD_LIST, tp, limit, offset, 0)
            : backend.call(CMD_LIST, tp, 0);

        if (!r.ok) return send_err(res, map_be(r), rid);

        size_t off = 0;
        json items = json::array();
        uint32_t total = 0;

        if (cfg.server_pagination) {
            total = read_u32(r.payload, off);
            uint32_t cnt = read_u32(r.payload, off);
            for (uint32_t i = 0; i < cnt; ++i) {
                json j;
                if (!parse_job_bytes(r.payload, off, j)) {
                    return send_err(res, err_backend_protocol(), rid);
                }
                items.push_back(j);
            }
        } else {
            uint32_t cnt = read_u32(r.payload, off);
            std::vector<json> all;
            for (uint32_t i = 0; i < cnt; ++i) {
                json j;
                if (!parse_job_bytes(r.payload, off, j)) {
                    return send_err(res, err_backend_protocol(), rid);
                }
                all.push_back(j);
            }
            total = all.size();
            for (size_t i = offset; i < all.size() && i < (size_t)offset + limit; ++i) {
                items.push_back(all[i]);
            }
        }

        res.status = 200;
        common_headers(res, rid);
        res.body = json{
            {"items", items},
            {"pagination", {
                {"limit", limit},
                {"offset", offset},
                {"total", total},
                {"has_more", offset + (int)items.size() < (int)total}
            }}
        }.dump();
    });

    srv.Post("/api/v1/tasks/claim", [&](const httplib::Request& req, httplib::Response& res) {
        std::string rid = req.get_header_value("X-Request-ID");
        if (rid.empty()) rid = gen_rid();
        if (!req_auth(req, res, auth, rid)) return;

        auto r = backend.call(CMD_START_NEXT, {}, 0);
        if (r.queue_empty) {
            res.status = 204;
            common_headers(res, rid);
            return;
        }
        if (!r.ok) return send_err(res, map_be(r), rid);

        res.status = 200;
        common_headers(res, rid);
        res.body = job_bytes_to_json(r.payload).dump();
    });

    srv.Post(R"(/api/v1/tasks/([^/]+)/complete)", [&](const httplib::Request& req, httplib::Response& res) {
        std::string rid = req.get_header_value("X-Request-ID");
        if (rid.empty()) rid = gen_rid();
        if (!req_auth(req, res, auth, rid)) return;

        std::vector<uint8_t> tp;
        write_short_string(tp, req.matches[1]);
        auto r = backend.call(CMD_COMPLETE, tp, 0);
        if (!r.ok) return send_err(res, map_be(r), rid);

        res.status = 200;
        common_headers(res, rid);
        res.body = job_bytes_to_json(r.payload).dump();
    });

    srv.Post(R"(/api/v1/tasks/([^/]+)/fail)", [&](const httplib::Request& req, httplib::Response& res) {
        std::string rid = req.get_header_value("X-Request-ID");
        if (rid.empty()) rid = gen_rid();
        if (!req_auth(req, res, auth, rid)) return;

        json body;
        try {
            body = json::parse(req.body);
        } catch (...) {
            return send_err(res, err_invalid_json(), rid);
        }

        if (!body.contains("error") || !body["error"].is_string() ||
            body["error"].get<std::string>().empty() ||
            body["error"].get<std::string>().size() > 512) {
            return send_err(res, err_validation("error 1..512"), rid);
        }

        std::vector<uint8_t> tp;
        write_short_string(tp, req.matches[1]);
        write_short_string(tp, body["error"].get<std::string>());
        auto r = backend.call(CMD_FAIL, tp, 0);
        if (!r.ok) return send_err(res, map_be(r), rid);

        res.status = 200;
        common_headers(res, rid);
        res.body = job_bytes_to_json(r.payload).dump();
    });

    srv.Post(R"(/api/v1/tasks/([^/]+)/cancel)", [&](const httplib::Request& req, httplib::Response& res) {
        std::string rid = req.get_header_value("X-Request-ID");
        if (rid.empty()) rid = gen_rid();
        if (!req_auth(req, res, auth, rid)) return;

        std::vector<uint8_t> tp;
        write_short_string(tp, req.matches[1]);
        auto r = backend.call(CMD_CANCEL, tp, 0);
        if (!r.ok) return send_err(res, map_be(r), rid);

        res.status = 200;
        common_headers(res, rid);
        res.body = job_bytes_to_json(r.payload).dump();
    });

    srv.Get("/api/v1/stats", [&](const httplib::Request& req, httplib::Response& res) {
        std::string rid = req.get_header_value("X-Request-ID");
        if (rid.empty()) rid = gen_rid();
        if (!req_auth(req, res, auth, rid)) return;

        auto r = backend.call(CMD_STATS, {}, 0);
        if (!r.ok) return send_err(res, map_be(r), rid);

        size_t off = 0;
        uint64_t total = read_u64(r.payload, off);
        uint64_t q = read_u64(r.payload, off);
        uint64_t run = read_u64(r.payload, off);
        uint64_t c = read_u64(r.payload, off);
        uint64_t f = read_u64(r.payload, off);
        uint64_t cn = read_u64(r.payload, off);
        uint8_t has = r.payload[off++];

        json j{
            {"total", total},
            {"queued", q},
            {"running", run},
            {"completed", c},
            {"failed", f},
            {"cancelled", cn},
            {"max_priority", has ? json(r.payload[off]) : json(nullptr)}
        };

        res.status = 200;
        common_headers(res, rid);
        res.body = j.dump();
    });

    srv.Get("/metrics", [&](const httplib::Request&, httplib::Response& res) {
        auto& m = pool.metrics();
        uint64_t wc = m.wait_count.load();
        double avg = wc ? (double)m.wait_ms_sum.load() / wc : 0.0;

        res.status = 200;
        res.set_header("Content-Type", "application/json; charset=utf-8");
        res.body = json{
            {"in_use", m.in_use.load()},
            {"idle", m.idle.load()},
            {"created", m.created.load()},
            {"discarded", m.discarded.load()},
            {"waiters", m.waiters.load()},
            {"avg_wait_ms", avg}
        }.dump();
    });
}

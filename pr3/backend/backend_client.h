#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <unordered_map>
#include <thread>
#include <atomic>
#include "pool/tcp_pool.h"

struct BackendResult {
    bool ok = false;
    bool not_found = false;
    bool invalid_transition = false;
    bool queue_empty = false;
    bool pool_exhausted = false;
    bool timeout = false;
    bool protocol_error = false;
    uint16_t error_code = 0;
    std::string error_message;
    std::vector<uint8_t> payload;
};

struct PendingRequest {
    std::mutex mu;
    std::condition_variable cv;
    bool done = false;
    bool error = false;
    std::vector<uint8_t> payload;
};

class MultiplexConn {
public:
    explicit MultiplexConn(std::shared_ptr<TcpConn> conn);
    ~MultiplexConn();

    bool start();
    void stop();

    BackendResult send_command(uint16_t cmd, const std::vector<uint8_t>& payload,
                               uint64_t req_id);

private:
    void reader_loop();

    std::shared_ptr<TcpConn> conn_;
    std::thread reader_;
    std::atomic<bool> running_{false};
    std::mutex mu_;
    std::unordered_map<uint64_t, std::shared_ptr<PendingRequest>> pending_;
};

class BackendClient {
public:
    explicit BackendClient(TcpPool& pool);
    ~BackendClient();

    BackendResult call(uint16_t cmd, const std::vector<uint8_t>& payload, uint64_t req_id);

    BackendResult call_paginated(uint16_t cmd, const std::vector<uint8_t>& payload,
                                 uint32_t limit, uint32_t offset, uint64_t req_id);

    BackendResult multiplex_call(uint16_t cmd, const std::vector<uint8_t>& payload,
                                 uint64_t req_id);

private:
    TcpPool& pool_;
    std::unique_ptr<MultiplexConn> mux_;
};

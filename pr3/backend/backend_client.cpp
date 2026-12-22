#include "backend_client.h"
#include "protocol.h"

static uint64_t next_internal_id() {
    static std::atomic<uint64_t> id{1000000};
    return id.fetch_add(1);
}

MultiplexConn::MultiplexConn(std::shared_ptr<TcpConn> conn)
    : conn_(std::move(conn)) {}

MultiplexConn::~MultiplexConn() {
    stop();
}

bool MultiplexConn::start() {
    if (running_) return true;
    running_ = true;
    reader_ = std::thread(&MultiplexConn::reader_loop, this);
    return true;
}

void MultiplexConn::stop() {
    if (!running_.exchange(false)) return;
    if (reader_.joinable()) reader_.join();

    std::lock_guard<std::mutex> lk(mu_);
    for (auto& [id, pending] : pending_) {
        std::lock_guard<std::mutex> plk(pending->mu);
        pending->done = true;
        pending->error = true;
        pending->cv.notify_all();
    }
    pending_.clear();

    if (conn_) {
        conn_->close_fd();
    }
}

void MultiplexConn::reader_loop() {
    while (running_) {
        uint8_t hb[20];
        if (!conn_->recv_exact(hb, 20, 2000)) break;

        FrameHeader h;
        decode_header(std::vector<uint8_t>(hb, hb + 20), h);

        if (h.magic[0] != 'T' || h.version != 1) break;

        std::vector<uint8_t> body(h.payload_len);
        if (h.payload_len && !conn_->recv_exact(body.data(), body.size(), 2000)) break;

        std::shared_ptr<PendingRequest> pending;
        {
            std::lock_guard<std::mutex> lk(mu_);
            auto it = pending_.find(h.request_id);
            if (it != pending_.end()) {
                pending = it->second;
                pending_.erase(it);
            }
        }
        if (!pending) continue;

        {
            std::lock_guard<std::mutex> plk(pending->mu);
            pending->done = true;
            pending->error = (h.msg_type == MSG_ERROR);
            pending->payload = std::move(body);
        }
        pending->cv.notify_all();
    }

    running_ = false;

    std::lock_guard<std::mutex> lk(mu_);
    for (auto& [id, pending] : pending_) {
        std::lock_guard<std::mutex> plk(pending->mu);
        pending->done = true;
        pending->error = true;
        pending->cv.notify_all();
    }
    pending_.clear();
}

BackendResult MultiplexConn::send_command(uint16_t cmd,
                                          const std::vector<uint8_t>& payload,
                                          uint64_t req_id) {
    BackendResult res;

    if (!running_ || !conn_ || !conn_->ready) {
        res.protocol_error = true;
        return res;
    }

    auto pending = std::make_shared<PendingRequest>();
    {
        std::lock_guard<std::mutex> lk(mu_);
        pending_[req_id] = pending;
    }

    auto frame = encode_frame(MSG_REQUEST, cmd, req_id, payload);
    if (!conn_->send_all(frame, 2000)) {
        {
            std::lock_guard<std::mutex> lk(mu_);
            pending_.erase(req_id);
        }
        res.timeout = true;
        return res;
    }

    {
        std::unique_lock<std::mutex> lk(pending->mu);
        if (!pending->cv.wait_for(lk, std::chrono::milliseconds(2000),
                                  [&] { return pending->done; })) {
            std::lock_guard<std::mutex> map_lk(mu_);
            pending_.erase(req_id);
            res.timeout = true;
            return res;
        }
    }

    if (pending->error) {
        size_t off = 0;
        if (pending->payload.size() >= 2) {
            res.error_code = read_u16(pending->payload, off);
            if (off < pending->payload.size()) {
                res.error_message = read_short_string(pending->payload, off);
            }
        }
        res.not_found = (res.error_code == ERR_NOT_FOUND);
        res.invalid_transition = (res.error_code == ERR_INVALID_TRANSITION);
        res.queue_empty = (res.error_code == ERR_QUEUE_EMPTY);
        res.protocol_error = (res.error_code == ERR_INVALID_FRAME ||
                              res.error_code == ERR_UNSUPPORTED_VERSION);
        return res;
    }

    res.ok = true;
    res.payload = std::move(pending->payload);
    return res;
}

BackendClient::BackendClient(TcpPool& p) : pool_(p) {}

BackendClient::~BackendClient() {
    if (mux_) mux_->stop();
}

BackendResult BackendClient::call(uint16_t cmd,
                                  const std::vector<uint8_t>& pl,
                                  uint64_t rid) {
    BackendResult r;

    auto c = pool_.acquire();
    if (!c) {
        r.pool_exhausted = true;
        return r;
    }

    auto f = encode_frame(MSG_REQUEST, cmd, rid, pl);
    if (!c->send_all(f, 2000)) {
        pool_.release(c, false);
        r.timeout = true;
        return r;
    }

    uint8_t hb[20];
    if (!c->recv_exact(hb, 20, 2000)) {
        pool_.release(c, false);
        r.timeout = true;
        return r;
    }

    FrameHeader h;
    decode_header(std::vector<uint8_t>(hb, hb + 20), h);

    if (h.magic[0] != 'T' || h.version != 1) {
        pool_.release(c, false);
        r.protocol_error = true;
        return r;
    }

    std::vector<uint8_t> body(h.payload_len);
    if (h.payload_len && !c->recv_exact(body.data(), body.size(), 2000)) {
        pool_.release(c, false);
        r.timeout = true;
        return r;
    }

    if (h.msg_type == MSG_ERROR) {
        size_t off = 0;
        r.error_code = read_u16(body, off);
        r.error_message = read_short_string(body, off);

        r.not_found = (r.error_code == ERR_NOT_FOUND);
        r.invalid_transition = (r.error_code == ERR_INVALID_TRANSITION);
        r.queue_empty = (r.error_code == ERR_QUEUE_EMPTY);
        r.protocol_error = (r.error_code == ERR_INVALID_FRAME ||
                            r.error_code == ERR_UNSUPPORTED_VERSION);

        pool_.release(c, !r.protocol_error);
        return r;
    }

    r.ok = true;
    r.payload = std::move(body);
    pool_.release(c, true);
    return r;
}

BackendResult BackendClient::call_paginated(uint16_t cmd,
                                            const std::vector<uint8_t>& pl,
                                            uint32_t limit,
                                            uint32_t offset,
                                            uint64_t rid) {
    std::vector<uint8_t> ext = pl;
    write_u32(ext, limit);
    write_u32(ext, offset);
    return call(cmd, ext, rid);
}

BackendResult BackendClient::multiplex_call(uint16_t cmd,
                                            const std::vector<uint8_t>& payload,
                                            uint64_t req_id) {
    if (!mux_) {
        auto conn = pool_.acquire();
        if (!conn) {
            BackendResult r;
            r.pool_exhausted = true;
            return r;
        }
        mux_ = std::make_unique<MultiplexConn>(conn);
        mux_->start();
    }

    auto result = mux_->send_command(cmd, payload, req_id);
    if (result.timeout || result.protocol_error) {
        mux_->stop();
        mux_.reset();
    }
    return result;
}

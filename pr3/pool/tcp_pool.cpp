#include "tcp_pool.h"
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/select.h>
#include <cstring>
#include <sstream>
#include <algorithm>
#include <iostream>

// TcpConn

TcpConn::~TcpConn() { close_fd(); }

void TcpConn::close_fd() {
    if (fd >= 0) { ::close(fd); fd = -1; }
    ready = false;
}

// Установка TCP-соединения с тайм-аутом connect_timeout_ms
// Используем неблокирующий connect + select, чтобы не зависнуть, если TCP-сервис недоступен или «висит» (503/504, не 500)
bool TcpConn::connect_to(const std::string& host, int port, int timeout_ms) {
    fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        close_fd();
        return false;
    }

    // Переводим сокет в неблокирующий режим на время connect
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    int rc = ::connect(fd, (sockaddr*)&addr, sizeof(addr));
    if (rc < 0 && errno != EINPROGRESS) { // мгновенная ошибка
        close_fd();
        return false;
    }
    if (rc < 0) {
        // Ждём завершения connect не дольше timeout_ms
        fd_set wf; FD_ZERO(&wf); FD_SET(fd, &wf);
        timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
        if (select(fd + 1, nullptr, &wf, nullptr, &tv) <= 0) {
            close_fd(); // тайм-аут connect
            return false;
        }
        int err = 0;
        socklen_t len = sizeof(err);
        getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
        if (err != 0) { // соединение отклонено/недоступно
            close_fd();
            return false;
        }
    }

    fcntl(fd, F_SETFL, flags); // возвращаем блокирующий режим
    return true;
}

// Ожидание готовности дескриптора (чтение/запись) с тайм-аутом
static bool wait_fd(int fd, bool for_write, int timeout_ms) {
    fd_set f; FD_ZERO(&f); FD_SET(fd, &f);
    timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
    return select(fd + 1,
                  for_write ? nullptr : &f,
                  for_write ? &f : nullptr,
                  nullptr, &tv) > 0;
}

bool TcpConn::send_all(const std::vector<uint8_t>& d, int timeout_ms) {
    size_t off = 0;
    while (off < d.size()) {
        if (!wait_fd(fd, true, timeout_ms)) return false; // тайм-аут записи
        ssize_t n = ::send(fd, d.data() + off, d.size() - off, MSG_NOSIGNAL);
        if (n <= 0) return false; // разрыв или ошибка
        off += n;
    }
    return true;
}

// Читаем ровно n байт. Для заголовка (20 байт) и тела (payload_len)
bool TcpConn::recv_exact(uint8_t* buf, size_t n, int timeout_ms) {
    size_t off = 0;
    while (off < n) {
        if (!wait_fd(fd, false, timeout_ms)) return false; // тайм-аут чтения
        ssize_t r = ::recv(fd, buf + off, n - off, 0);
        if (r <= 0) return false; // EOF или ошибка
        off += r;
    }
    return true;
}

// TcpPool

TcpPool::TcpPool(const std::string& h, int p,
                 const std::string& t, PoolConfig c)
    : host_(h), port_(p), token_(t), cfg_(c) {

    // Прогрев min_conns
    for (int i = 0; i < cfg_.min_conns; ++i) {
        auto conn = make_ready();
        if (conn) {
            std::lock_guard<std::mutex> lk(mu_);
            free_.push_back(conn);
            total_++;
            m_.idle++;
        }
    }

    // Фоновый поток периодического PING (health_interval_ms), проверяет простаивающие соединения
    health_thread_ = std::thread(&TcpPool::health_loop, this);
}

TcpPool::~TcpPool() { shutdown(); }

// Жизненный цикл нового соединения
bool TcpPool::handshake(TcpConn& c) {
    // 1) HELLO с версией 1 — обязательный первый кадр
    auto hello = encode_frame(MSG_REQUEST, CMD_HELLO, 1, {1});
    if (!c.send_all(hello, cfg_.io_timeout_ms)) return false;

    uint8_t hb[20];
    if (!c.recv_exact(hb, 20, cfg_.io_timeout_ms)) return false;
    FrameHeader h;
    decode_header(std::vector<uint8_t>(hb, hb + 20), h);
    if (h.msg_type == MSG_ERROR) return false; // сервер не принял версию

    std::vector<uint8_t> pl(h.payload_len);
    if (h.payload_len && !c.recv_exact(pl.data(), pl.size(), cfg_.io_timeout_ms))
        return false;

    // 2) AUTH служебным токеном
    if (!token_.empty()) {
        std::vector<uint8_t> tp;
        write_short_string(tp, token_);
        auto af = encode_frame(MSG_REQUEST, CMD_AUTH, 2, tp);
        if (!c.send_all(af, cfg_.io_timeout_ms)) return false;

        if (!c.recv_exact(hb, 20, cfg_.io_timeout_ms)) return false;
        decode_header(std::vector<uint8_t>(hb, hb + 20), h);
        if (h.msg_type == MSG_ERROR) return false; // ошибка служебной авторизации

        std::vector<uint8_t> ap(h.payload_len);
        if (h.payload_len && !c.recv_exact(ap.data(), ap.size(), cfg_.io_timeout_ms))
            return false;
    }

    c.ready = true; // только теперь соединение READY
    return true;
}

std::shared_ptr<TcpConn> TcpPool::make_ready() {
    auto c = std::make_shared<TcpConn>();

    // Идентификатор для логов
    std::ostringstream o;
    o << "conn-" << m_.created.load();
    c->id = o.str();

    if (!c->connect_to(host_, port_, cfg_.connect_timeout_ms)) return nullptr;
    if (!handshake(*c)) { c->close_fd(); return nullptr; }

    c->last_used = std::chrono::steady_clock::now();
    m_.created++;
    return c;
}

// Выдача соединения
std::shared_ptr<TcpConn> TcpPool::acquire() {
    std::unique_lock<std::mutex> lk(mu_);

    if (shutting_down_) return nullptr; // запрет новых выдач

    auto t0 = std::chrono::steady_clock::now();
    auto deadline = t0 + std::chrono::milliseconds(cfg_.acquire_timeout_ms);

    while (true) {
        // 1) Есть готовое READY-соединение
        if (!free_.empty()) {
            auto c = free_.front();
            free_.pop_front();
            m_.idle--;
            m_.in_use++;
            c->last_used = std::chrono::steady_clock::now();

            // Метрика ожидания
            auto w = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now() - t0).count();
            m_.wait_ms_sum += w;
            m_.wait_count++;
            return c;
        }

        // 2) Свободных нет, но лимит не достигнут — создаём новое
        if (total_ < cfg_.max_conns) {
            total_++;
            m_.in_use++;
            lk.unlock();              // создание соединения — вне мьютекса
            auto c = make_ready();
            lk.lock();
            if (!c) {                 // не удалось подключиться/аутентифицироваться
                total_--;
                m_.in_use--;
                cv_.notify_one();
                return nullptr;       // -> 503 backend_unavailable
            }
            return c;
        }

        // 3) Лимит достигнут — ждём в очереди
        if (waiters_ >= cfg_.wait_queue_limit)
            return nullptr;           // очередь переполнена -> 503 backend_pool_exhausted

        waiters_++;
        m_.waiters++;
        if (cv_.wait_until(lk, deadline) == std::cv_status::timeout) {
            waiters_--;
            m_.waiters--;
            return nullptr;           // acquire timeout -> 503 backend_pool_exhausted
        }
        waiters_--;
        m_.waiters--;
        // После пробуждения — снова проверяем free_/total_ в начале цикла
    }
}

// Возврат соединения
// ok=true  -> соединение READY, кладём обратно в free_;
// ok=false -> закрываем (DISCARD) и уменьшаем total_, чтобы пул создал замену.
// Повреждённое соединение НИКОГДА не возвращается в пул.

void TcpPool::release(std::shared_ptr<TcpConn> c, bool ok) {
    if (!c) return;
    std::lock_guard<std::mutex> lk(mu_);
    m_.in_use--;

    if (shutting_down_ || !ok || !c->ready) {
        c->close_fd();               // DISCARD
        total_--;
        m_.discarded++;
        cv_.notify_one();            // разбудить ожидающего — слот освободился
        return;
    }

    m_.idle++;
    free_.push_back(c);              // возврат в пул
    cv_.notify_one();
}

// Readiness (короткий PING через соединение из пула)
bool TcpPool::ready_check(int timeout_ms) {
    auto c = acquire();
    if (!c) return false;

    auto f = encode_frame(MSG_REQUEST, CMD_PING, 99, {});
    bool ok = c->send_all(f, timeout_ms);
    uint8_t hb[20];
    if (ok) ok = c->recv_exact(hb, 20, timeout_ms);
    if (ok) {
        FrameHeader h;
        decode_header(std::vector<uint8_t>(hb, hb + 20), h);
        ok = (h.msg_type == MSG_RESPONSE);
        std::vector<uint8_t> pl(h.payload_len);
        if (ok && h.payload_len)
            ok = c->recv_exact(pl.data(), pl.size(), timeout_ms);
    }
    release(c, ok);
    return ok;
}

// Фоновый PING простаивающих соединений
void TcpPool::health_loop() {
    while (!stop_health_) {
        std::this_thread::sleep_for(std::chrono::milliseconds(cfg_.health_interval_ms));
        if (shutting_down_) break;

        // Копируем список свободных, чтобы не держать мьютекс при I/O
        std::vector<std::shared_ptr<TcpConn>> to_check;
        {
            std::lock_guard<std::mutex> lk(mu_);
            for (auto& c : free_) to_check.push_back(c);
        }

        for (auto& c : to_check) {
            auto f = encode_frame(MSG_REQUEST, CMD_PING, 777, {});
            bool ok = c->send_all(f, cfg_.io_timeout_ms);
            uint8_t hb[20];
            if (ok) ok = c->recv_exact(hb, 20, cfg_.io_timeout_ms);
            if (ok) {
                FrameHeader h;
                decode_header(std::vector<uint8_t>(hb, hb + 20), h);
                ok = (h.msg_type == MSG_RESPONSE);
                std::vector<uint8_t> pl(h.payload_len);
                if (ok && h.payload_len)
                    ok = c->recv_exact(pl.data(), pl.size(), cfg_.io_timeout_ms);
            }
            if (!ok) {
                // Соединение умерло — убираем из free_ и закрываем
                std::lock_guard<std::mutex> lk(mu_);
                auto it = std::find(free_.begin(), free_.end(), c);
                if (it != free_.end()) {
                    free_.erase(it);
                    total_--;
                    m_.idle--;
                    c->close_fd();
                    m_.discarded++;
                }
            }
        }
    }
}

// Запрещаем новые выдачи и закрываем все свободные соединения (активные (выданные) соединения закроются при release())
void TcpPool::shutdown() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        shutting_down_ = true;
        for (auto& c : free_) c->close_fd();
        free_.clear();
    }
    stop_health_ = true;
    if (health_thread_.joinable()) health_thread_.join();
    cv_.notify_all();
}

#pragma once

#include <string>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <memory>
#include <chrono>
#include <atomic>
#include <thread>
#include "protocol.h"

// ПАРАМЕТРЫ ПУЛА
struct PoolConfig {
    int min_conns = 2;              // минимум заранее готовых READY-соединений (прогрев при старте)
    int max_conns = 8;              // жёсткий верхний предел (пул никогда не превышает max)
    int acquire_timeout_ms = 2000;  // сколько HTTP-обработчик ждёт свободное соединение
    int connect_timeout_ms = 1000;  // тайм-аут установки нового TCP-соединения
    int io_timeout_ms = 2000;       // тайм-аут чтения/записи одной бинарной команды
    int idle_timeout_ms = 60000;    // максимальный простой соединения (для фоновой чистки)
    int health_interval_ms = 10000; // период фонового PING простаивающих соединений
    int wait_queue_limit = 64;      // предел ожидающих HTTP-обработчиков
};

// МЕТРИКИ ПУЛА (позволяют увидеть занятые соединения и ожидание)
struct PoolMetrics {
    std::atomic<int> in_use{0};       // сколько соединений сейчас выдано (BORROWED)
    std::atomic<int> idle{0};         // сколько лежит в free_ (READY)
    std::atomic<int> created{0};      // всего успешно созданных (прошли CONNECT+HELLO+AUTH)
    std::atomic<int> discarded{0};    // сколько выброшено (ошибка / протокол / shutdown)
    std::atomic<int> waiters{0};      // сколько обработчиков сейчас ждут соединение
    std::atomic<uint64_t> wait_ms_sum{0}; // суммарное время ожидания (мс)
    std::atomic<uint64_t> wait_count{0};  // число замеров ожидания
};

// ОДНО TCP-СОЕДИНЕНИЕ
class TcpConn {
public:
    int fd = -1;                    // дескриптор сокета
    std::string id;                 // безопасный идентификатор для логов
    std::chrono::steady_clock::time_point last_used; // для idle timeout
    bool ready = false;             // true только после HELLO (+AUTH)

    ~TcpConn();
    void close_fd();

    bool connect_to(const std::string& host, int port, int timeout_ms);
    bool send_all(const std::vector<uint8_t>& data, int timeout_ms);
    bool recv_exact(uint8_t* buf, size_t n, int timeout_ms);
};

// ПУЛ ГОТОВЫХ СОЕДИНЕНИЙ
class TcpPool {
public:
    TcpPool(const std::string& host, int port,
            const std::string& token, PoolConfig cfg);
    ~TcpPool();

    // Забрать READY-соединение. Ждёт не дольше acquire_timeout_ms и не более wait_queue_limit ожидающих
    std::shared_ptr<TcpConn> acquire();

    // Вернуть соединение:
    // ok=true  -> READY, кладём обратно в free_;
    // ok=false -> DISCARD (закрыть) и уменьшить total_, чтобы пул создал замену.
    void release(std::shared_ptr<TcpConn> conn, bool ok);

    // Проверка readiness (взять соединение, послать PING, вернуть)
    bool ready_check(int timeout_ms);

    // Graceful shutdown (запретить выдачи и закрыть свободные)
    void shutdown();

    PoolMetrics& metrics() { return m_; }

private:
    std::shared_ptr<TcpConn> make_ready(); // CONNECT -> HELLO -> AUTH -> READY
    bool handshake(TcpConn& c);            // HELLO + (AUTH, если token не пуст)
    void health_loop();                    // фоновый PING простаивающих

    std::string host_;
    int port_;
    std::string token_;                    // служебный токен (не клиентский!)
    PoolConfig cfg_;

    std::mutex mu_;                        // защищает free_, total_, waiters_, shutting_down_
    std::condition_variable cv_;           // ожидание свободного соединения
    std::deque<std::shared_ptr<TcpConn>> free_; // READY-соединения
    int total_ = 0;                        // всего живых (free_ + выданные)
    int waiters_ = 0;                      // сколько сейчас ждут в acquire()
    bool shutting_down_ = false;

    std::thread health_thread_;            // фоновый поток PING
    std::atomic<bool> stop_health_{false};

    PoolMetrics m_;
};

#include <iostream>
#include <thread>
#include <mutex>
#include <vector>
#include <cstring>
#include <fstream>
#include <netinet/in.h>
#include <unistd.h>
#include <arpa/inet.h>
#include "../core/JobCore.h"
#include "../codec/protocol.h"

#include <chrono>
//Текущее время в Unix-миллисекундах
static uint64_t now_ms() {
	using namespace std::chrono;
	return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

// ГЛОБАЛЬНЫЕ ПЕРЕМЕННЫЕ

std::mutex core_mutex;

// Указатель на ядро из первой практики
JobCore* core = nullptr;

// Режим работы сервера (open или protected)
bool protected_mode = false;

// Список допустимых токенов (читается из файла при старте)
std::vector<std::string> valid_tokens;

// Максимальный размер payload (1 МБ)
const uint32_t MAX_PAYLOAD = 1024 * 1024;

// УТИЛИТЫ ДЛЯ ОТПРАВКИ И КОДИРОВАНИЯ

// Сериализует запись задания в байты
std::vector<uint8_t> encode_job(const JobNode* j) {
    std::vector<uint8_t> buf;
    write_short_string(buf, j->id);
    write_short_string(buf, j->type);
    write_long_string(buf, j->payload);
    buf.push_back(static_cast<uint8_t>(j->priority));
    buf.push_back(status_to_code(j->status));
    write_u64(buf, now_ms()); // created_at (Unix ms)
    write_u64(buf, now_ms()); // updated_at (Unix ms)
    write_short_string(buf, j->error);
    return buf;
}

// Отправляет клиенту кадр ERROR с текстовым сообщением
void send_error(int sock, uint64_t req_id, uint16_t cmd, uint16_t err, const std::string& msg) {
    std::vector<uint8_t> p;
    write_u16(p, err);
    write_short_string(p, msg);
    auto f = encode_frame(MSG_ERROR, cmd, req_id, p);
    send(sock, f.data(), f.size(), MSG_NOSIGNAL);
}

// Отправляет клиенту успешный кадр RESPONSE
void send_response(int sock, uint16_t cmd, uint64_t req_id, const std::vector<uint8_t>& payload) {
    auto f = encode_frame(MSG_RESPONSE, cmd, req_id, payload);
    send(sock, f.data(), f.size(), MSG_NOSIGNAL);
}

// ОБРАБОТЧИК ОДНОГО КЛИЕНТА (в отдельном потоке)

// CONNECTED -> (HELLO) -> READY (open) / AUTH_REQUIRED (protected) -> (AUTH) -> READY
void handle_client(int sock) {
    bool hello_ok = false;
    bool auth_ok = !protected_mode;   // в открытом режиме авторизация не нужна
    int auth_attempts = 0;

    while (true) {
        // Читаем ровно 20 байт заголовка
        uint8_t hbuf[20];
        if (recv(sock, hbuf, 20, MSG_WAITALL) != 20) break;
        std::vector<uint8_t> hv(hbuf, hbuf + 20);
        FrameHeader h;
        decode_header(hv, h);
        
        // Проверка магии и версии
        if (strncmp(h.magic, "TSK1", 4) != 0) {
            send_error(sock, h.request_id, h.command, ERR_INVALID_FRAME, "Bad magic");
            break;
        }
        if (h.version != 1) {
            send_error(sock, h.request_id, h.command, ERR_UNSUPPORTED_VERSION, "Bad version");
            break;
        }
        if (h.payload_len > MAX_PAYLOAD) {
            send_error(sock, h.request_id, h.command, ERR_MESSAGE_TOO_LARGE, "Too large");
            break;
        }

        // Читаем payload
        std::vector<uint8_t> payload(h.payload_len);
        if (h.payload_len > 0) {
            if (recv(sock, payload.data(), h.payload_len, MSG_WAITALL) != (ssize_t)h.payload_len) break;
        }

        // Обработка команд

        // HELLO (согласование версии)
        if (h.command == CMD_HELLO) {
            if (h.payload_len != 1 || payload[0] != 1) {
                send_error(sock, h.request_id, h.command, ERR_UNSUPPORTED_VERSION, "Only v1");
            } else {
                hello_ok = true;
                send_response(sock, h.command, h.request_id, {1});
            }
            continue;
        }
        
        // Если HELLO не было — все остальные команды отклоняются
        if (!hello_ok) {
            send_error(sock, h.request_id, h.command, ERR_UNAUTHORIZED, "Send HELLO first");
            continue;
        }

        // AUTH (только в защищённом режиме)
        if (h.command == CMD_AUTH) {
            if (!protected_mode) {
                send_error(sock, h.request_id, h.command, ERR_INVALID_ARGUMENTS, "Open mode");
                continue;
            }
            size_t off = 0;
            std::string token = read_short_string(payload, off);
            bool ok = false;
            for (auto& t : valid_tokens) if (t == token) { ok = true; break; }
            if (ok) {
                auth_ok = true;
                send_response(sock, h.command, h.request_id, {});
            } else {
                if (++auth_attempts >= 3) {
                    send_error(sock, h.request_id, h.command, ERR_INVALID_TOKEN, "Too many attempts");
                    break; // закрываем соединение (п.9 ТЗ)
                }
                send_error(sock, h.request_id, h.command, ERR_INVALID_TOKEN, "Bad token");
            }
            continue;
        }

        // Проверка авторизации для прикладных команд
        if (protected_mode && !auth_ok && h.command != CMD_PING && h.command != CMD_QUIT) {
            send_error(sock, h.request_id, h.command, ERR_UNAUTHORIZED, "Auth required");
            continue;
        }

        // QUIT (закрытие соединения)
        if (h.command == CMD_QUIT) {
            send_response(sock, h.command, h.request_id, {});
            break;
        }
        
        // PING (без блокировки ядра)
        if (h.command == CMD_PING) {
            send_response(sock, h.command, h.request_id, {});
            continue;
        }

        // ПРИКЛАДНЫЕ КОМАНДЫ

        std::lock_guard<std::mutex> lock(core_mutex);
        try {
            if (h.command == CMD_CREATE) {
                size_t off = 0;
                std::string type = read_short_string(payload, off);
                uint8_t priority = payload[off++];
                std::string pl = read_long_string(payload, off);
                if (priority > 100) {
                    send_error(sock, h.request_id, h.command, ERR_INVALID_ARGUMENTS, "Priority 0..100");
                } else {
                    std::string id = core->create_job(type, priority, pl);
                    std::vector<uint8_t> rp;
                    write_short_string(rp, id);
                    send_response(sock, h.command, h.request_id, rp);
                }
            }
            else if (h.command == CMD_GET) {
                size_t off = 0;
                std::string id = read_short_string(payload, off);
                JobNode* j = core->get_job(id);
                if (!j) send_error(sock, h.request_id, h.command, ERR_NOT_FOUND, "Not found");
                else send_response(sock, h.command, h.request_id, encode_job(j));
            }
            else if (h.command == CMD_LIST) {
   		size_t off = 0;
    		uint8_t has_filter = payload[off++];
    		uint8_t filter_code = has_filter ? payload[off++] : 0;
    		std::string filter_str = has_filter ? status_to_string(filter_code) : "";

 	    // Если после фильтра есть >= 8 байт — клиент передал limit/offset
	    bool paginated = (off + 8 <= payload.size());
	    uint32_t limit = 0, offset = 0;
	    if (paginated) {
	        limit  = read_u32(payload, off);
	        offset = read_u32(payload, off);
	    }

	    // Порядок списка — порядок DynamicArray (порядок создания)
	    std::vector<JobNode*> matched;
	    auto& jobs = core->get_all_jobs();
	    for (size_t i = 0; i < jobs.size(); ++i) {
	        JobNode* j = jobs.get(i);
	        if (filter_str.empty() || j->status == filter_str) matched.push_back(j);
	    }

	    std::vector<uint8_t> rp;
	    if (paginated) {
	        // Формат: total(u32), count(u32), count * encode_job
	        write_u32(rp, (uint32_t)matched.size());
	        uint32_t cnt = 0;
	        std::vector<uint8_t> body;
	        for (size_t i = offset; i < matched.size() && i < (size_t)offset + limit; ++i) {
	            auto enc = encode_job(matched[i]);
	            body.insert(body.end(), enc.begin(), enc.end());
	            cnt++;
	        }
	        write_u32(rp, cnt);
	        rp.insert(rp.end(), body.begin(), body.end());
	    } else {
	        // Базовый формат: count(u32), count * encode_job
	        write_u32(rp, (uint32_t)matched.size());
	        for (auto* j : matched) {
	            auto enc = encode_job(j);
	            rp.insert(rp.end(), enc.begin(), enc.end());
	        }
	    }
	    send_response(sock, h.command, h.request_id, rp);
	}
            else if (h.command == CMD_START_NEXT) {
                // Атомарно: под мьютексом выбираем и переводим в RUNNING
                JobNode* j = core->start_next();
                if (!j) send_error(sock, h.request_id, h.command, ERR_QUEUE_EMPTY, "Empty");
                else send_response(sock, h.command, h.request_id, encode_job(j));
            }
            else if (h.command == CMD_COMPLETE) {
                size_t off = 0;
                std::string id = read_short_string(payload, off);
                if (!core->complete_job(id)) {
                    send_error(sock, h.request_id, h.command, ERR_INVALID_TRANSITION, "Invalid transition");
                } else {
                    send_response(sock, h.command, h.request_id, encode_job(core->get_job(id)));
                }
            }
            else if (h.command == CMD_FAIL) {
                size_t off = 0;
                std::string id = read_short_string(payload, off);
                std::string err = read_short_string(payload, off);
                if (!core->fail_job(id, err)) {
                    send_error(sock, h.request_id, h.command, ERR_INVALID_TRANSITION, "Invalid transition");
                } else {
                    send_response(sock, h.command, h.request_id, encode_job(core->get_job(id)));
                }
            }
            else if (h.command == CMD_CANCEL) {
                size_t off = 0;
                std::string id = read_short_string(payload, off);
                if (!core->cancel_job(id)) {
                    send_error(sock, h.request_id, h.command, ERR_INVALID_TRANSITION, "Invalid transition");
                } else {
                    send_response(sock, h.command, h.request_id, encode_job(core->get_job(id)));
                }
            }
            else if (h.command == CMD_STATS) {
                size_t total = core->get_all_jobs().size();
                uint64_t q = 0, r = 0, c = 0, f = 0, cn = 0;
                for (size_t i = 0; i < total; ++i) {
                    auto s = core->get_all_jobs().get(i)->status;
                    if (s == "queued") q++;
                    else if (s == "running") r++;
                    else if (s == "completed") c++;
                    else if (s == "failed") f++;
                    else if (s == "cancelled") cn++;
                }
                std::vector<uint8_t> rp;
                // 6 счётчиков по uint64 (п.7 ТЗ)
                write_u64(rp, total); write_u64(rp, q); write_u64(rp, r);
                write_u64(rp, c); write_u64(rp, f); write_u64(rp, cn);
                
                // Ищем максимальный приоритет среди queued
                int max_p = -1;
                for (size_t i = 0; i < total; ++i) {
                    auto* j = core->get_all_jobs().get(i);
                    if (j->status == "queued" && j->priority > max_p) max_p = j->priority;
                }
                // has_max_priority: uint8 + (если 1) max_priority: uint8
                if (max_p >= 0) {
                    rp.push_back(1);
                    rp.push_back(static_cast<uint8_t>(max_p));
                } else {
                    rp.push_back(0);
                }
                send_response(sock, h.command, h.request_id, rp);
            }
            else {
                send_error(sock, h.request_id, h.command, ERR_UNKNOWN_COMMAND, "Unknown");
            }
        } catch (const std::exception& e) {
            // Любое исключение из ядра не должно ронять сервер
            send_error(sock, h.request_id, h.command, ERR_INTERNAL_ERROR, e.what());
        }
    }
    close(sock);
}

// ТОЧКА ВХОДА

int main(int argc, char* argv[]) {
    int port = 9000;
    std::string token_file = "";
    
    // Разбор аргументов командной строки
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--open") protected_mode = false;
        else if (a == "--protected") protected_mode = true;
        else if (a == "--port" && i + 1 < argc) port = std::stoi(argv[++i]);
        else if (a == "--token-file" && i + 1 < argc) token_file = argv[++i];
    }
    
    // Проверка конфигурации защищённого режима
    if (protected_mode) {
        if (token_file.empty()) {
            std::cerr << "Protected mode needs --token-file\n";
            return 1;
        }
        std::ifstream tf(token_file);
        std::string line;
        while (std::getline(tf, line)) {
            if (!line.empty() && line[0] != '#') valid_tokens.push_back(line);
        }
        if (valid_tokens.empty()) {
            std::cerr << "Token file is empty\n";
            return 1;
        }
    }

    // Инициализация ядра и загрузка состояния
    core = new JobCore("server_state.json");
    core->load_state();

    // Создание TCP-сокета
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);
    
    if (bind(server_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        std::cerr << "Bind failed\n";
        return 1;
    }
    listen(server_fd, 10);
    std::cout << "Server listening on " << port << "\n";

    // Главный цикл: принимаем соединения и запускаем поток на каждое
    while (true) {
        int client = accept(server_fd, nullptr, nullptr);
        if (client >= 0) std::thread(handle_client, client).detach();
    }
    
    delete core;
    return 0;
}

#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <cstring>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include "../codec/protocol.h"

// ГЛОБАЛЬНЫЕ ПЕРЕМЕННЫЕ КЛИЕНТА

int sock = -1;        // дескриптор сокета (для соединения с сервером)
uint64_t req_id = 1;  // счётчик запросов (request_id должен уникально идентифицировать запрос)

// ОТПРАВКА ЗАПРОСА И ЧТЕНИЕ ОТВЕТА

bool send_and_recv(uint16_t cmd, const std::vector<uint8_t>& payload, FrameHeader& out_h, std::vector<uint8_t>& out_p) {
    // Формируем полный кадр и отправляем
    auto f = encode_frame(MSG_REQUEST, cmd, req_id++, payload);
    if (send(sock, f.data(), f.size(), 0) != (ssize_t)f.size()) return false;

    // Читаем заголовок ответа (ровно 20 байт)
    uint8_t hbuf[20];
    if (recv(sock, hbuf, 20, MSG_WAITALL) != 20) return false;
    std::vector<uint8_t> hv(hbuf, hbuf + 20);
    decode_header(hv, out_h);
    
    // Читаем payload ответа
    out_p.resize(out_h.payload_len);
    if (out_h.payload_len > 0 && recv(sock, out_p.data(), out_h.payload_len, MSG_WAITALL) != (ssize_t)out_h.payload_len) return false;
    return true;
}

// УТИЛИТА ДЛЯ ВЫВОДА ЗАДАНИЯ

void print_job(const std::vector<uint8_t>& p) {
    size_t off = 0; // курсор внутри массива байтов
    
    // 1. id (короткая строка)
    std::string id = read_short_string(p, off);
    // 2. type (короткая строка)
    std::string type = read_short_string(p, off);
    // 3. payload (длинная строка)
    std::string payload = read_long_string(p, off);
    // 4. priority (uint8)
    uint8_t pr = p[off++];
    // 5. status (uint8, код)
    uint8_t st = p[off++];
    // 6. created_at (uint64) и 7. updated_at (uint64) — пропускаем
    off += 16;
    // 8. error (короткая строка)
    std::string err = read_short_string(p, off);
    
    std::cout << "ID: " << id << " | Type: " << type << " | Pr: " << (int)pr
              << " | Status: " << status_to_string(st)
              << " | Payload: " << payload
              << (err.empty() ? "" : " | Error: " + err) << "\n";
}

// ТОЧКА ВХОДА

int main(int argc, char* argv[]) {
    // Параметры по умолчанию
    std::string ip = "127.0.0.1";
    int port = 9000;
    std::string token = "";
    std::vector<std::string> args;

    // Разбор аргументов командной строки
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--server" && i + 1 < argc) {
            // Формат: --server 127.0.0.1:9000
            std::string addr = argv[++i];
            auto c = addr.find(':');
            if (c != std::string::npos) { 
                ip = addr.substr(0, c); 
                port = std::stoi(addr.substr(c + 1)); 
            }
        } else if (a == "--token-file" && i + 1 < argc) {
            // Читаем токен из файла (не печатаем его в консоль!)
            std::ifstream tf(argv[++i]);
            std::getline(tf, token);
        } else {
            args.push_back(a);
        }
    }
    if (args.empty()) {
        std::cerr << "Usage: client <command> [args]\n";
        return 1;
    }

    // Установка TCP-соединения с сервером
    sock = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, ip.c_str(), &addr.sin_addr);
    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        std::cerr << "Connect failed\n";
        return 1;
    }

    FrameHeader h; 
    std::vector<uint8_t> p;

    // HELLO (Отправляем версию протокола 1. Сервер должен ответить версией 1.)
    if (!send_and_recv(CMD_HELLO, {1}, h, p)) return 1;
    
    // AUTH (если есть токен)
    if (!token.empty()) {
        std::vector<uint8_t> tp;
        write_short_string(tp, token);
        send_and_recv(CMD_AUTH, tp, h, p);
        if (h.msg_type == MSG_ERROR) {
            std::cerr << "Auth failed\n";
            return 1;
        }
    }

    // Выполнение основной команды
    std::string cmd = args[0];
    if (cmd == "ping") {
        send_and_recv(CMD_PING, {}, h, p);
        std::cout << "PONG\n";
    }
    else if (cmd == "create") {
        std::string type = "default", pl = "";
        int pr = 50;
        for (size_t i = 1; i < args.size(); ++i) {
            if (args[i] == "--type" && i + 1 < args.size()) type = args[++i];
            else if (args[i] == "--priority" && i + 1 < args.size()) pr = std::stoi(args[++i]);
            else if (args[i] == "--payload" && i + 1 < args.size()) pl = args[++i];
        }
        // Формируем payload: type (short) + priority (u8) + payload (long)
        std::vector<uint8_t> tp;
        write_short_string(tp, type);
        tp.push_back(pr);
        write_long_string(tp, pl);
        
        send_and_recv(CMD_CREATE, tp, h, p);
        if (h.msg_type == MSG_ERROR) { std::cerr << "Error\n"; return 1; }
        size_t off = 0;
        std::cout << "Created: " << read_short_string(p, off) << "\n";
    }
    else if (cmd == "list") {
        std::vector<uint8_t> tp = {0}; // без фильтра (has_filter = 0)
        for (size_t i = 1; i < args.size(); ++i) {
            if (args[i] == "--status" && i + 1 < args.size()) {
                tp[0] = 1; // has_filter = 1
                tp.push_back(status_to_code(args[i + 1]));
            }
        }
        send_and_recv(CMD_LIST, tp, h, p);
        size_t off = 0;
        uint32_t cnt = read_u32(p, off); // количество записей
        std::cout << "Total: " << cnt << "\n";
        for (uint32_t i = 0; i < cnt; ++i) {
            // Читаем поля id и type для вывода
            std::string id = read_short_string(p, off);
            std::string type = read_short_string(p, off);
            std::string pl = read_long_string(p, off);
            off++; off++;
            off += 16;
            std::string err = read_short_string(p, off);
            std::cout << "  " << id << " | " << type << "\n";
        }
    }
    else if (cmd == "start-next") {
        send_and_recv(CMD_START_NEXT, {}, h, p);
        if (h.msg_type == MSG_ERROR) std::cout << "Queue is empty\n";
        else print_job(p);
    }
    else {
        std::cerr << "Unknown command\n";
    }

    // Завершение соединения
    close(sock);
    return 0;
}

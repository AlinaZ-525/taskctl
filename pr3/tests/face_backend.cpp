#include <iostream>
#include <thread>
#include <vector>
#include <cstring>
#include <netinet/in.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <chrono>
#include "../third_party/protocol.h"

static bool g_slow = false, g_broken = false, g_close = false, g_protected = false;
static std::string g_token = "secret_backend_token";

static void send_frame(int sock, uint8_t type, uint16_t cmd, uint64_t rid,
                       const std::vector<uint8_t>& payload) {
    auto f = encode_frame(type, cmd, rid, payload);
    send(sock, f.data(), f.size(), MSG_NOSIGNAL);
}

static void handle(int sock) {
    bool hello = false, auth = !g_protected;
    while (true) {
        uint8_t hb[20];
        if (recv(sock, hb, 20, MSG_WAITALL) != 20) break;
        FrameHeader h; decode_header(std::vector<uint8_t>(hb, hb+20), h);
        if (strncmp(h.magic, "TSK1", 4) != 0) break;
        std::vector<uint8_t> pl(h.payload_len);
        if (h.payload_len && recv(sock, pl.data(), pl.size(), MSG_WAITALL) != (ssize_t)pl.size()) break;

        if (h.command == CMD_HELLO) {
            hello = true;
            if (g_close) { close(sock); return; }
            send_frame(sock, MSG_RESPONSE, h.command, h.request_id, {1});
            continue;
        }
        if (g_protected && h.command == CMD_AUTH) {
            size_t off = 0; std::string t = read_short_string(pl, off);
            if (t == g_token) { auth = true; send_frame(sock, MSG_RESPONSE, h.command, h.request_id, {}); }
            else { std::vector<uint8_t> e; write_u16(e, ERR_INVALID_TOKEN); write_short_string(e, "bad token");
                   send_frame(sock, MSG_ERROR, h.command, h.request_id, e); }
            continue;
        }
        if (!hello || !auth) { continue; }
        if (g_slow) std::this_thread::sleep_for(std::chrono::seconds(3));
        if (g_broken) {
            // шлём битый заголовок (не TSK1) — Web API должен вернуть 502
            uint8_t bad[20] = {'X','X','X','X', 9, 9, 0,0, 0,0,0,0,0,0,0,0, 0,0,0,0};
            send(sock, bad, 20, MSG_NOSIGNAL);
            close(sock); return;
        }
        // PING и прочее — пустой успешный ответ
        send_frame(sock, MSG_RESPONSE, h.command, h.request_id, {});
    }
    close(sock);
}

int main(int argc, char* argv[]) {
    int port = 9100;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--slow") g_slow = true;
        else if (a == "--broken") g_broken = true;
        else if (a == "--close") g_close = true;
        else if (a == "--protected") g_protected = true;
        else if (a == "--port" && i + 1 < argc) port = std::stoi(argv[++i]);
        else if (a == "--token" && i + 1 < argc) g_token = argv[++i];
    }
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1; setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = INADDR_ANY; a.sin_port = htons(port);
    bind(fd, (sockaddr*)&a, sizeof(a)); listen(fd, 10);
    std::cout << "fake backend on " << port << "\n";
    while (true) {
        int c = accept(fd, nullptr, nullptr);
        if (c >= 0) std::thread(handle, c).detach();
    }
}

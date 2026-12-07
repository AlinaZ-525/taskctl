#include "../codec/protocol.h"
#include <cassert>
#include <iostream>

// Тест 1: Точные 20 байт заголовка (TSK1, версия 1, тип запроса, команда PING, req_id=1, payload=0)
void test_header_bytes() {
    auto frame = encode_frame(MSG_REQUEST, CMD_PING, 1, {});
    // Ожидаемые байты (Big-Endian):
    assert(frame.size() == 20);
    assert(frame[0] == 'T' && frame[1] == 'S' && frame[2] == 'K' && frame[3] == '1');
    assert(frame[4] == 0x01);
    assert(frame[5] == 0x01);
    assert(frame[6] == 0x00 && frame[7] == 0x03);
    for (int i = 8; i < 15; ++i) assert(frame[i] == 0);
    assert(frame[15] == 0x01);
    for (int i = 16; i < 20; ++i) assert(frame[i] == 0);
    std::cout << "[OK] Точные байты заголовка\n";
}

// Тест 2: Цикл encode -> decode
void test_roundtrip() {
    std::vector<uint8_t> p;
    write_short_string(p, "test");
    write_u64(p, 123456789);
    
    auto frame = encode_frame(MSG_REQUEST, CMD_CREATE, 99, p);
    FrameHeader h;
    std::vector<uint8_t> hv(frame.begin(), frame.begin() + 20);
    assert(decode_header(hv, h));
    
    assert(h.command == CMD_CREATE);
    assert(h.request_id == 99);
    assert(h.payload_len == p.size());
    
    size_t off = 0;
    std::vector<uint8_t> payload_part(frame.begin() + 20, frame.end());
    assert(read_short_string(payload_part, off) == "test");
    assert(read_u64(payload_part, off) == 123456789);
    std::cout << "[OK] Roundtrip encode/decode\n";
}

// Тест 3: Граничные значения
void test_boundaries() {
    std::vector<uint8_t> p;
    write_u16(p, 65535);
    write_u32(p, 4294967295);
    write_u64(p, 18446744073709551615ULL);
    
    size_t off = 0;
    assert(read_u16(p, off) == 65535);
    assert(read_u32(p, off) == 4294967295);
    assert(read_u64(p, off) == 18446744073709551615ULL);
    std::cout << "[OK] Граничные значения\n";
}

int main() {
    test_header_bytes();
    test_roundtrip();
    test_boundaries();
    std::cout << "All codec tests passed!\n";
    return 0;
}

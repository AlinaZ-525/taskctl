#include "protocol.h"

void write_u16(std::vector<uint8_t>& buf, uint16_t val) {
    buf.push_back((val >> 8) & 0xFF);
    buf.push_back(val & 0xFF);
}
void write_u32(std::vector<uint8_t>& buf, uint32_t val) {
    buf.push_back((val >> 24) & 0xFF);
    buf.push_back((val >> 16) & 0xFF);
    buf.push_back((val >> 8) & 0xFF);
    buf.push_back(val & 0xFF);
}
void write_u64(std::vector<uint8_t>& buf, uint64_t val) {
    for (int i = 7; i >= 0; --i) buf.push_back((val >> (i * 8)) & 0xFF);
}

void write_short_string(std::vector<uint8_t>& buf, const std::string& s) {
    write_u16(buf, static_cast<uint16_t>(s.size()));
    buf.insert(buf.end(), s.begin(), s.end());
}
void write_long_string(std::vector<uint8_t>& buf, const std::string& s) {
    write_u32(buf, static_cast<uint32_t>(s.size()));
    buf.insert(buf.end(), s.begin(), s.end());
}

uint16_t read_u16(const std::vector<uint8_t>& buf, size_t& offset) {
    uint16_t val = (buf[offset] << 8) | buf[offset + 1];
    offset += 2;
    return val;
}
uint32_t read_u32(const std::vector<uint8_t>& buf, size_t& offset) {
    uint32_t val = (buf[offset] << 24) | (buf[offset + 1] << 16) | (buf[offset + 2] << 8) | buf[offset + 3];
    offset += 4;
    return val;
}
uint64_t read_u64(const std::vector<uint8_t>& buf, size_t& offset) {
    uint64_t val = 0;
    for (int i = 0; i < 8; ++i) val = (val << 8) | buf[offset + i];
    offset += 8;
    return val;
}

std::string read_short_string(const std::vector<uint8_t>& buf, size_t& offset) {
    uint16_t len = read_u16(buf, offset);
    std::string s(buf.begin() + offset, buf.begin() + offset + len);
    offset += len;
    return s;
}
std::string read_long_string(const std::vector<uint8_t>& buf, size_t& offset) {
    uint32_t len = read_u32(buf, offset);
    std::string s(buf.begin() + offset, buf.begin() + offset + len);
    offset += len;
    return s;
}

std::vector<uint8_t> encode_frame(uint8_t type, uint16_t cmd, uint64_t req_id, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> buf;
    buf.reserve(20 + payload.size());
    buf.push_back('T'); buf.push_back('S'); buf.push_back('K'); buf.push_back('1');
    buf.push_back(1);
    buf.push_back(type);
    write_u16(buf, cmd);
    write_u64(buf, req_id);
    write_u32(buf, static_cast<uint32_t>(payload.size()));
    buf.insert(buf.end(), payload.begin(), payload.end());
    return buf;
}

bool decode_header(const std::vector<uint8_t>& buf, FrameHeader& out_hdr) {
    if (buf.size() < 20) return false;
    memcpy(out_hdr.magic, buf.data(), 4);
    out_hdr.version = buf[4];
    out_hdr.msg_type = buf[5];
    out_hdr.command = (buf[6] << 8) | buf[7];
    out_hdr.request_id = 0;
    for (int i = 8; i < 16; ++i) out_hdr.request_id = (out_hdr.request_id << 8) | buf[i];
    out_hdr.payload_len = (buf[16] << 24) | (buf[17] << 16) | (buf[18] << 8) | buf[19];
    return true;
}

uint8_t status_to_code(const std::string& s) {
    if (s == "queued") return STATUS_QUEUED;
    if (s == "running") return STATUS_RUNNING;
    if (s == "completed") return STATUS_COMPLETED;
    if (s == "failed") return STATUS_FAILED;
    if (s == "cancelled") return STATUS_CANCELLED;
    return 0;
}
std::string status_to_string(uint8_t code) {
    switch (code) {
        case STATUS_QUEUED: return "queued";
        case STATUS_RUNNING: return "running";
        case STATUS_COMPLETED: return "completed";
        case STATUS_FAILED: return "failed";
        case STATUS_CANCELLED: return "cancelled";
    }
    return "unknown";
}

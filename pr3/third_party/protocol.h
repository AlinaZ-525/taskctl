#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <fstream>
#include <stdexcept>
#include <cstring>

constexpr uint8_t MSG_REQUEST = 1;
constexpr uint8_t MSG_RESPONSE = 2;
constexpr uint8_t MSG_ERROR = 3;

constexpr uint16_t CMD_HELLO = 0x0001;
constexpr uint16_t CMD_AUTH = 0x0002;
constexpr uint16_t CMD_PING = 0x0003;
constexpr uint16_t CMD_QUIT = 0x0004;
constexpr uint16_t CMD_CREATE = 0x0101;
constexpr uint16_t CMD_GET = 0x0102;
constexpr uint16_t CMD_LIST = 0x0103;
constexpr uint16_t CMD_START_NEXT = 0x0104;
constexpr uint16_t CMD_COMPLETE = 0x0105;
constexpr uint16_t CMD_FAIL = 0x0106;
constexpr uint16_t CMD_CANCEL = 0x0107;
constexpr uint16_t CMD_STATS = 0x0108;

constexpr uint16_t ERR_INVALID_FRAME = 1;
constexpr uint16_t ERR_UNSUPPORTED_VERSION = 2;
constexpr uint16_t ERR_UNKNOWN_COMMAND = 3;
constexpr uint16_t ERR_UNAUTHORIZED = 4;
constexpr uint16_t ERR_INVALID_TOKEN = 5;
constexpr uint16_t ERR_NOT_FOUND = 6;
constexpr uint16_t ERR_INVALID_TRANSITION = 7;
constexpr uint16_t ERR_QUEUE_EMPTY = 8;
constexpr uint16_t ERR_MESSAGE_TOO_LARGE = 9;
constexpr uint16_t ERR_INVALID_UTF8 = 10;
constexpr uint16_t ERR_INVALID_ARGUMENTS = 11;
constexpr uint16_t ERR_INTERNAL_ERROR = 12;

constexpr uint8_t STATUS_QUEUED = 1;
constexpr uint8_t STATUS_RUNNING = 2;
constexpr uint8_t STATUS_COMPLETED = 3;
constexpr uint8_t STATUS_FAILED = 4;
constexpr uint8_t STATUS_CANCELLED = 5;

struct FrameHeader {
    char magic[4];
    uint8_t version;
    uint8_t msg_type;
    uint16_t command;
    uint64_t request_id;
    uint32_t payload_len;
};

void write_u16(std::vector<uint8_t>& buf, uint16_t val);
void write_u32(std::vector<uint8_t>& buf, uint32_t val);
void write_u64(std::vector<uint8_t>& buf, uint64_t val);
void write_short_string(std::vector<uint8_t>& buf, const std::string& s);
void write_long_string(std::vector<uint8_t>& buf, const std::string& s);

uint16_t read_u16(const std::vector<uint8_t>& buf, size_t& offset);
uint32_t read_u32(const std::vector<uint8_t>& buf, size_t& offset);
uint64_t read_u64(const std::vector<uint8_t>& buf, size_t& offset);
std::string read_short_string(const std::vector<uint8_t>& buf, size_t& offset);
std::string read_long_string(const std::vector<uint8_t>& buf, size_t& offset);

std::vector<uint8_t> encode_frame(uint8_t type, uint16_t cmd, uint64_t req_id, const std::vector<uint8_t>& payload);
bool decode_header(const std::vector<uint8_t>& buf, FrameHeader& out_hdr);

uint8_t status_to_code(const std::string& s);
std::string status_to_string(uint8_t code);

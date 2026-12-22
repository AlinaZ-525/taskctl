#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include <nlohmann/json.hpp>

std::string status_to_str(uint8_t code);
uint8_t status_from_str(const std::string& s);
uint64_t now_unix_ms();
std::string unix_ms_to_rfc3339(uint64_t ms);

bool parse_job_bytes(const std::vector<uint8_t>& body, size_t& off, nlohmann::json& out);
nlohmann::json job_bytes_to_json(const std::vector<uint8_t>& body, bool id_only = false);

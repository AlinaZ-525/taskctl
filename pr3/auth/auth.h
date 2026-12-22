#pragma once
#include <string>
#include <vector>
#include <mutex>
#include <unordered_map>
#include <chrono>

// Результат проверки Authorization
enum class AuthResult {
    OK,            // токен принят
    MISSING,       // нет заголовка или схема не Bearer -> 401
    INVALID_TOKEN, // токен неизвестен -> 401
    RATE_LIMITED   // токен верный, но превышен лимит -> 429
};

class Auth {
public:
    Auth(std::string token_file, int rate_limit_rps);
    AuthResult check(const std::string& header_value, std::string* out_token = nullptr);
    bool reload();   // SIGHUP: перечитать файл токенов
    void set_rate_limit(int rps);
private:
    bool check_rate(const std::string& token);
    std::string file_;
    std::vector<std::string> tokens_;
    mutable std::mutex mu_;
    int rps_ = 0;
    std::unordered_map<std::string,
        std::pair<std::chrono::steady_clock::time_point, int>> rl_;
};

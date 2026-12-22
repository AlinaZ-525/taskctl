#include "auth.h"
#include "config/config.h"
#include <algorithm>

Auth::Auth(std::string f, int rps) : file_(std::move(f)), rps_(rps) { reload(); }

bool Auth::reload() {
    auto t = load_tokens(file_);
    if (t.empty()) return false;
    std::lock_guard<std::mutex> lk(mu_);
    tokens_ = std::move(t);
    return true;
}
void Auth::set_rate_limit(int rps) { std::lock_guard<std::mutex> lk(mu_); rps_ = rps; }

bool Auth::check_rate(const std::string& tok) {
    if (rps_ <= 0) return true;
    auto now = std::chrono::steady_clock::now();
    auto& st = rl_[tok];
    if (now - st.first > std::chrono::seconds(1)) { st.first = now; st.second = 0; }
    if (st.second >= rps_) return false;
    st.second++;
    return true;
}

AuthResult Auth::check(const std::string& h, std::string* out) {
    const std::string p = "Bearer ";
    if (h.size() <= p.size() || h.compare(0, p.size(), p) != 0) return AuthResult::MISSING;
    std::string t = h.substr(p.size());
    if (t.empty()) return AuthResult::MISSING;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (std::find(tokens_.begin(), tokens_.end(), t) == tokens_.end())
            return AuthResult::INVALID_TOKEN;
    }
    if (out) *out = t;
    return check_rate(t) ? AuthResult::OK : AuthResult::RATE_LIMITED;
}

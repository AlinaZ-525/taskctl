#pragma once
#include <string>
#include <nlohmann/json.hpp>

struct ApiError {
    int http_status;
    std::string code;
    std::string message;
    nlohmann::json details = nullptr;
};

nlohmann::json make_error_json(const ApiError& e, const std::string& rid);

ApiError err_unauthorized();
ApiError err_invalid_json();
ApiError err_validation(const std::string& d);
ApiError err_not_found();
ApiError err_invalid_transition();
ApiError err_too_large();
ApiError err_unsupported_media();
ApiError err_method_not_allowed();
ApiError err_backend_unavailable();
ApiError err_pool_exhausted();
ApiError err_backend_timeout();
ApiError err_backend_protocol();
ApiError err_internal();
ApiError err_rate_limited();

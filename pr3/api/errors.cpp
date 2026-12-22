#include "errors.h"

nlohmann::json make_error_json(const ApiError& e, const std::string& rid) {
    return nlohmann::json{
        {"error", {
            {"code", e.code},
            {"message", e.message},
            {"request_id", rid},
            {"details", e.details}
        }}
    };
}

ApiError err_unauthorized() {
    return {401, "unauthorized", "Bearer token is missing or invalid", nullptr};
}

ApiError err_invalid_json() {
    return {400, "invalid_json", "Request body is not valid JSON", nullptr};
}

ApiError err_validation(const std::string& d) {
    return {422, "validation_failed", "Validation failed", d};
}

ApiError err_not_found() {
    return {404, "task_not_found", "Task was not found", nullptr};
}

ApiError err_invalid_transition() {
    return {409, "invalid_transition", "Invalid state transition", nullptr};
}

ApiError err_too_large() {
    return {413, "payload_too_large", "Request body too large", nullptr};
}

ApiError err_unsupported_media() {
    return {415, "unsupported_media_type", "Content-Type must be application/json", nullptr};
}

ApiError err_method_not_allowed() {
    return {405, "method_not_allowed", "Method not allowed", nullptr};
}

ApiError err_backend_unavailable() {
    return {503, "backend_unavailable", "Backend service unavailable", nullptr};
}

ApiError err_pool_exhausted() {
    return {503, "backend_pool_exhausted", "Connection pool exhausted", nullptr};
}

ApiError err_backend_timeout() {
    return {504, "backend_timeout", "Backend operation timeout", nullptr};
}

ApiError err_backend_protocol() {
    return {502, "backend_protocol_error", "Invalid backend response", nullptr};
}

ApiError err_internal() {
    return {500, "internal_error", "Unexpected error", nullptr};
}

ApiError err_rate_limited() {
    return {429, "rate_limited", "Too many requests", nullptr};
}

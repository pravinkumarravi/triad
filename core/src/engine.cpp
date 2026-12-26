#include "triad/engine.hpp"
#include <cstdio>

namespace triad {

Engine::Engine(std::string app_origin)
    : app_origin_(std::move(app_origin)) {}

bool Engine::is_allowed_origin(const std::string& origin) const {
    if (origin.empty()) {
        return false;
    }
    if (origin == app_origin_) {
        return true;
    }
    // Allow trailing slash normalization: https://app.example == https://app.example/
    if (!app_origin_.empty() && app_origin_.back() == '/') {
        return origin == app_origin_.substr(0, app_origin_.size() - 1);
    }
    return origin == app_origin_ + "/";
}

void Engine::set_runtime_sender(SendCallback fn) { send_to_runtime_ = std::move(fn); }
void Engine::set_php_sender(SendCallback fn)     { send_to_php_ = std::move(fn); }
void Engine::set_device_sender(SendCallback fn)  { send_to_device_ = std::move(fn); }
void Engine::set_ui_sender(SendCallback fn)      { send_to_ui_ = std::move(fn); }

void Engine::on_ui_bridge_message(const std::string& raw_json, const std::string& origin) {
    if (shutting_down_.load()) {
        return;
    }
    if (!is_allowed_origin(origin)) {
        std::fprintf(stderr, "[triad-core] Rejected bridge message from disallowed origin: %s\n", origin.c_str());
        return;
    }

    Message msg;
    std::string err;
    if (!message_from_json(raw_json, msg, err)) {
        std::fprintf(stderr, "[triad-core] Invalid bridge envelope: %s\n", err.c_str());
        return;
    }

    if (msg.id.empty() || msg.method.empty()) {
        std::fprintf(stderr, "[triad-core] Rejected bridge message missing id or method\n");
        return;
    }

    // Enforce architecture rule: UI -> C++ core -> QuickJS router. No side channels.
    msg.from = Endpoint::Ui;
    msg.to = Endpoint::Runtime;
    post_to_runtime(std::move(msg));
}

void Engine::post_to_runtime(Message msg) {
    if (send_to_runtime_) {
        send_to_runtime_(std::move(msg));
    }
}

void Engine::post_to_php(Message msg) {
    if (send_to_php_) {
        send_to_php_(std::move(msg));
    }
}

void Engine::post_to_device(Message msg) {
    if (send_to_device_) {
        send_to_device_(std::move(msg));
    }
}

void Engine::post_to_ui(Message msg) {
    if (send_to_ui_) {
        send_to_ui_(std::move(msg));
    }
}

void Engine::request_shutdown() {
    shutting_down_.store(true);
}

} // namespace triad

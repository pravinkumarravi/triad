#pragma once

#include <atomic>
#include <functional>
#include <string>
#include "triad/message.hpp"
#include "triad/platform_view.hpp"
#include "triad/queue.hpp"

namespace triad {

class Engine {
public:
    using SendCallback = std::function<void(Message)>;

    explicit Engine(std::string app_origin);

    bool is_allowed_origin(const std::string& origin) const;

    // Wired by Runtime thread, PHP thread, and Device plugin hosts.
    void set_runtime_sender(SendCallback fn);
    void set_php_sender(SendCallback fn);
    void set_device_sender(SendCallback fn);
    void set_ui_sender(SendCallback fn);

    // Entry point from UI bridge (origin-checked).
    void on_ui_bridge_message(const std::string& raw_json, const std::string& origin);

    // Message bus routing (every UI call goes UI -> core -> Runtime(QuickJS) -> PHP/Device).
    void post_to_runtime(Message msg);
    void post_to_php(Message msg);
    void post_to_device(Message msg);
    void post_to_ui(Message msg);

    void request_shutdown();
    bool is_shutting_down() const { return shutting_down_.load(); }

    const std::string& app_origin() const { return app_origin_; }

private:
    std::string app_origin_;
    std::atomic<bool> shutting_down_{false};
    SendCallback send_to_runtime_;
    SendCallback send_to_php_;
    SendCallback send_to_device_;
    SendCallback send_to_ui_;
};

} // namespace triad

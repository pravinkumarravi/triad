#pragma once

#include <atomic>
#include <string>
#include "triad/platform_view.hpp"

namespace triad {

class WindowsView : public IPlatformView {
public:
    WindowsView();
    ~WindowsView() override;

    bool create(const std::string& title, int width, int height, bool debug,
                const std::string& public_dir, const std::string& app_origin) override;
    void set_title(const std::string& title) override;
    void set_size(int width, int height, SizeHint hint) override;
    void navigate(const std::string& url) override;
    void set_html(const std::string& html) override;
    void eval(const std::string& js) override;
    void inject_script(const std::string& js) override;
    void dispatch(std::function<void()> fn) override;
    void close() override;

    void set_message_handler(BridgeMessageHandler handler) override;
    void set_close_handler(CloseHandler handler) override;
    void run() override;

private:
    static bool is_webview2_runtime_installed();
    void setup_webview2_hooks();
    std::string current_origin() const;

    void* webview_ = nullptr; // webview_t
    std::string public_dir_;
    std::string app_origin_;
    BridgeMessageHandler message_handler_;
    CloseHandler close_handler_;
    std::atomic<bool> closed_{false};
};

} // namespace triad

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace triad {

enum class SizeHint : int32_t {
    None = 0,
    Min = 1,
    Max = 2,
    Fixed = 3
};

using BridgeMessageHandler = std::function<void(const std::string& raw_json, const std::string& origin)>;
using CloseHandler = std::function<void()>;

// The ONLY platform-specific UI interface. Shared code never includes platform headers.
class IPlatformView {
public:
    virtual ~IPlatformView() = default;

    virtual bool create(const std::string& title, int width, int height, bool debug,
                        const std::string& public_dir, const std::string& app_origin) = 0;
    virtual void set_title(const std::string& title) = 0;
    virtual void set_size(int width, int height, SizeHint hint) = 0;
    virtual void navigate(const std::string& url) = 0;
    virtual void set_html(const std::string& html) = 0;
    virtual void eval(const std::string& js) = 0;
    virtual void inject_script(const std::string& js) = 0;
    virtual void dispatch(std::function<void()> fn) = 0;
    virtual void close() = 0;

    virtual void set_message_handler(BridgeMessageHandler handler) = 0;
    virtual void set_close_handler(CloseHandler handler) = 0;

    // Runs the native UI event loop on the main thread until close().
    virtual void run() = 0;
};

} // namespace triad

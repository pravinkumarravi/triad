#pragma once

#include <atomic>
#include <string>
#include <thread>
#include "triad/engine.hpp"
#include "triad/message.hpp"
#include "triad/platform_view.hpp"
#include "triad/queue.hpp"

namespace triad {

// Dedicated PHP thread: the ONLY thread that touches libphp (NTS Embed SAPI).
// Uses a condition-variable queue; run() blocks only the PHP thread.
class PhpHost {
public:
    PhpHost(Engine& engine, IPlatformView& view, std::string app_dir, std::string data_dir);
    ~PhpHost();

    PhpHost(const PhpHost&) = delete;
    PhpHost& operator=(const PhpHost&) = delete;

    void start();
    void stop();
    void enqueue(Message msg);

    // Internal accessors for the native WebView PHP extension callbacks.
    Engine& engine() { return engine_; }
    IPlatformView& view() { return view_; }
    ThreadSafeQueue<Message>& inbox() { return inbox_; }
    std::atomic<bool>& stop_requested() { return stop_requested_; }
    const std::string& app_dir() const { return app_dir_; }

private:
    void thread_main();

    Engine& engine_;
    IPlatformView& view_;
    std::string app_dir_;
    std::string data_dir_;
    ThreadSafeQueue<Message> inbox_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::thread thread_;
};

} // namespace triad

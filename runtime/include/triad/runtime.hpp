#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include "triad/engine.hpp"
#include "triad/message.hpp"
#include "triad/queue.hpp"

struct uv_loop_s;
struct uv_async_s;
struct JSRuntime;
struct JSContext;

namespace triad {

// Dedicated Runtime thread: the ONLY thread that touches QuickJS and libuv.
// Woken via uv_async_send; drains JS_ExecutePendingJob after every callback.
class RuntimeHost {
public:
    explicit RuntimeHost(Engine& engine);
    ~RuntimeHost();

    RuntimeHost(const RuntimeHost&) = delete;
    RuntimeHost& operator=(const RuntimeHost&) = delete;

    // Optional path to app/bridge.js (ES module importing from 'triad').
    void set_bridge_script(std::string path);

    void start();
    void stop();
    void enqueue(Message msg);

private:
    void thread_main();
    void drain_inbox();
    void drain_jobs();
    void handle_message(const Message& msg);
    void dispatch_to_js_router(const Message& msg);
    bool load_bridge_module();

    Engine& engine_;
    std::string bridge_script_path_;
    ThreadSafeQueue<Message> inbox_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::mutex init_mutex_;
    std::condition_variable init_cv_;
    bool initialized_ = false;
    std::thread thread_;

    uv_loop_s* loop_ = nullptr;
    uv_async_s* wake_handle_ = nullptr;
    uv_async_s* stop_handle_ = nullptr;
    JSRuntime* js_rt_ = nullptr;
    JSContext* js_ctx_ = nullptr;
};

} // namespace triad

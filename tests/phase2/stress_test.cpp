#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>

#include "triad/engine.hpp"
#include "triad/php_host.hpp"
#include "triad/platform_view.hpp"
#include "triad/runtime.hpp"

namespace {

class HeadlessView : public triad::IPlatformView {
public:
    bool create(const std::string&, int, int, bool, const std::string&, const std::string&) override { return true; }
    void set_title(const std::string&) override {}
    void set_size(int, int, triad::SizeHint) override {}
    void navigate(const std::string&) override {}
    void set_html(const std::string&) override {}
    void eval(const std::string&) override {}
    void inject_script(const std::string&) override {}
    void dispatch(std::function<void()> fn) override { if (fn) fn(); }
    void close() override {}
    void set_message_handler(triad::BridgeMessageHandler) override {}
    void set_close_handler(triad::CloseHandler) override {}
    void run() override {}
};

void write_file(const std::filesystem::path& p, const std::string& content) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream ofs(p, std::ios::binary);
    ofs << content;
}

} // namespace

int main() {
    auto tmp = std::filesystem::temp_directory_path() / "triad_phase2_stress";
    std::filesystem::remove_all(tmp);
    auto app_dir = tmp / "app";
    auto data_dir = tmp / "data";
    std::filesystem::create_directories(data_dir);

    write_file(app_dir / "main.php", R"PHP(<?php
$view = new WebView('StressTest', 800, 600);
$view->bind('echo', fn(array $args) => $args['n'] ?? 0)
     ->bind('greet', fn(array $args) => 'Hello, ' . ($args['name'] ?? 'World'))
     ->bind('fail', function (array $args) { throw new RuntimeException('intentional_php_error'); })
     ->bind('slow', function (array $args) { sleep(5); return 'slept_5s'; })
     ->run();
)PHP");

    write_file(app_dir / "bridge.js", R"JS(
import { route, php, ui } from 'triad';

route('combo', async (args) => {
  const n = await php.echo({ n: args.n });
  return n * 2;
});

route('localPing', async (args) => {
  return { ok: true, seq: args.seq };
});

route('emitTest', async (args) => {
  ui.emit('stress_event', { n: args.n });
  return 'emitted';
});
)JS");

    triad::Engine engine("https://app.example/");
    HeadlessView view;
    triad::RuntimeHost runtime(engine);
    triad::PhpHost php(engine, view, app_dir.string(), data_dir.string());

    std::mutex resp_mutex;
    std::condition_variable resp_cv;
    std::map<std::string, triad::Message> responses;
    std::atomic<int> events_received{0};

    engine.set_runtime_sender([&runtime](triad::Message msg) {
        runtime.enqueue(std::move(msg));
    });
    engine.set_php_sender([&php](triad::Message msg) {
        php.enqueue(std::move(msg));
    });
    engine.set_ui_sender([&](triad::Message msg) {
        if (msg.kind == triad::MessageKind::Event) {
            events_received.fetch_add(1);
            return;
        }
        if (msg.kind == triad::MessageKind::Response) {
            std::lock_guard<std::mutex> lock(resp_mutex);
            responses[msg.id] = std::move(msg);
            resp_cv.notify_all();
        }
    });

    runtime.set_bridge_script((app_dir / "bridge.js").string());
    runtime.start();
    php.start();

    // Give PHP a brief moment to register bound handlers before blasting requests.
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    // ---- TEST 1: 10,000 mixed calls ----
    const int kTotalCalls = 10000;
    auto t0 = std::chrono::steady_clock::now();

    for (int i = 0; i < kTotalCalls; ++i) {
        triad::Message m;
        m.id = "c_" + std::to_string(i);
        m.from = triad::Endpoint::Ui;
        m.to = triad::Endpoint::Runtime;
        m.kind = triad::MessageKind::Request;

        int bucket = i % 5;
        if (bucket == 0) {
            m.method = "php.echo";
            m.payload = {{"n", i}};
        } else if (bucket == 1) {
            m.method = "combo"; // bridge.js -> php.echo -> transform
            m.payload = {{"n", i}};
        } else if (bucket == 2) {
            m.method = "localPing"; // bridge.js only
            m.payload = {{"seq", i}};
        } else if (bucket == 3) {
            m.method = "emitTest"; // bridge.js -> ui.emit event
            m.payload = {{"n", i}};
        } else {
            m.method = "php.fail"; // intentional PHP exception
            m.payload = {};
        }

        engine.post_to_runtime(std::move(m));
    }

    {
        std::unique_lock<std::mutex> lock(resp_mutex);
        bool done = resp_cv.wait_for(lock, std::chrono::seconds(60), [&] {
            return static_cast<int>(responses.size()) >= kTotalCalls;
        });
        if (!done) {
            std::fprintf(stderr, "FAIL: Only received %zu / %d replies before timeout!\n",
                         responses.size(), kTotalCalls);
            php.stop();
            runtime.stop();
            return 1;
        }
    }

    auto t1 = std::chrono::steady_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();

    int bad = 0;
    for (int i = 0; i < kTotalCalls; ++i) {
        std::string id = "c_" + std::to_string(i);
        const auto& r = responses.at(id);
        int bucket = i % 5;
        if (bucket == 0) {
            if (!r.error.is_null() || r.payload != i) ++bad;
        } else if (bucket == 1) {
            if (!r.error.is_null() || r.payload != i * 2) ++bad;
        } else if (bucket == 2) {
            if (!r.error.is_null() || r.payload["ok"] != true || r.payload["seq"] != i) ++bad;
        } else if (bucket == 3) {
            if (!r.error.is_null() || r.payload != "emitted") ++bad;
        } else {
            if (r.error.is_null() || r.error["code"] != "PHP_ERROR") ++bad;
        }
    }

    std::printf("TEST 1 PASS: %d mixed calls completed in %lld ms (errors=%d, events=%d)\n",
                kTotalCalls, static_cast<long long>(ms), bad, events_received.load());
    if (bad != 0 || events_received.load() != kTotalCalls / 5) {
        std::fprintf(stderr, "FAIL: mismatch in payloads or events\n");
        php.stop();
        runtime.stop();
        return 2;
    }

    // ---- TEST 2: Responsiveness while PHP sleeps for 5s + timeout check ----
    {
        triad::Message slow;
        slow.id = "slow_1";
        slow.from = triad::Endpoint::Ui;
        slow.to = triad::Endpoint::Runtime;
        slow.kind = triad::MessageKind::Request;
        slow.method = "php.slow";
        slow.timeout_ms = 10000;
        engine.post_to_runtime(std::move(slow));

        // Send a request that must time out quickly while PHP is blocked in sleep(5).
        triad::Message timed_out;
        timed_out.id = "timeout_1";
        timed_out.from = triad::Endpoint::Ui;
        timed_out.to = triad::Endpoint::Runtime;
        timed_out.kind = triad::MessageKind::Request;
        timed_out.method = "php.echo";
        timed_out.payload = {{"n", 42}};
        timed_out.timeout_ms = 150;
        engine.post_to_runtime(std::move(timed_out));

        std::this_thread::sleep_for(std::chrono::milliseconds(200));

        // Fire 100 localPing calls while PHP is STILL sleeping!
        auto s0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 100; ++i) {
            triad::Message ping;
            ping.id = "ping_" + std::to_string(i);
            ping.from = triad::Endpoint::Ui;
            ping.to = triad::Endpoint::Runtime;
            ping.kind = triad::MessageKind::Request;
            ping.method = "localPing";
            ping.payload = {{"seq", i}};
            engine.post_to_runtime(std::move(ping));
        }

        {
            std::unique_lock<std::mutex> lock(resp_mutex);
            bool pings_done = resp_cv.wait_for(lock, std::chrono::seconds(2), [&] {
                for (int i = 0; i < 100; ++i) {
                    if (responses.find("ping_" + std::to_string(i)) == responses.end()) return false;
                }
                return responses.find("timeout_1") != responses.end();
            });
            auto s1 = std::chrono::steady_clock::now();
            auto ping_ms = std::chrono::duration_cast<std::chrono::milliseconds>(s1 - s0).count();

            if (!pings_done) {
                std::fprintf(stderr, "FAIL: Runtime blocked while PHP slept!\n");
                php.stop();
                runtime.stop();
                return 3;
            }
            const auto& to_resp = responses.at("timeout_1");
            if (to_resp.error.is_null() || to_resp.error["code"] != "TIMEOUT") {
                std::fprintf(stderr, "FAIL: Expected TIMEOUT error, got %s\n", to_resp.error.dump().c_str());
                php.stop();
                runtime.stop();
                return 4;
            }
            std::printf("TEST 2 PASS: 100 bridge.js calls answered in %lld ms while PHP slept 5s; timeout_1 fired with code=TIMEOUT\n",
                        static_cast<long long>(ping_ms));
        }

        // Wait for slow_1 reply to confirm PHP recovers cleanly.
        {
            std::unique_lock<std::mutex> lock(resp_mutex);
            bool slow_done = resp_cv.wait_for(lock, std::chrono::seconds(10), [&] {
                return responses.find("slow_1") != responses.end();
            });
            if (!slow_done || responses.at("slow_1").payload != "slept_5s") {
                std::fprintf(stderr, "FAIL: slow_1 did not finish cleanly\n");
                php.stop();
                runtime.stop();
                return 5;
            }
            std::printf("TEST 3 PASS: php.slow returned 'slept_5s' cleanly\n");
        }
    }

    engine.request_shutdown();
    php.stop();
    runtime.stop();

    std::filesystem::remove_all(tmp);
    std::printf("ALL PHASE 2 CHECKS PASSED!\n");
    return 0;
}

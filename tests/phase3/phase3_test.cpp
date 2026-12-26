#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include "triad/engine.hpp"
#include "triad/php_host.hpp"
#include "triad/platform_view.hpp"
#include "triad/plugin.hpp"
#include "triad/runtime.hpp"
#include "windows_plugins.hpp"

namespace {

class HeadlessView : public triad::IPlatformView {
public:
    bool create(const std::string&, int, int, bool, const std::string&, const std::string&) override { return true; }
    void set_title(const std::string&) override {}
    void set_size(int, int, triad::SizeHint) override {}
    void navigate(const std::string&) override {}
    void set_html(const std::string& html) override {
        last_html = html;
        html_updated.store(true);
    }
    void eval(const std::string&) override {}
    void inject_script(const std::string&) override {}
    void dispatch(std::function<void()> fn) override { if (fn) fn(); }
    void close() override {}
    void set_message_handler(triad::BridgeMessageHandler) override {}
    void set_close_handler(triad::CloseHandler) override {}
    void run() override {}

    std::string last_html;
    std::atomic<bool> html_updated{false};
};

void write_file(const std::filesystem::path& p, const std::string& content) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream ofs(p, std::ios::binary);
    ofs << content;
}

} // namespace

int main(int argc, char** argv) {
    auto tmp = std::filesystem::temp_directory_path() / "triad_phase3_test";
    std::filesystem::remove_all(tmp);
    auto app_dir = tmp / "app";
    auto data_dir = tmp / "data";
    std::filesystem::create_directories(data_dir);

    write_file(app_dir / "main.php", R"PHP(<?php
$view = new WebView('Phase3Test', 800, 600);
$view->onRequest(function (array $req): array {
    return ['status' => 200, 'path' => $req['path'] ?? '/'];
});
$view->bind('saveNote', function (array $args) use ($view): array {
    $db = new SQLite3(getenv('TRIAD_DATA_DIR') . '/notes.sqlite');
    $db->exec('CREATE TABLE IF NOT EXISTS notes (id INTEGER PRIMARY KEY AUTOINCREMENT, body TEXT NOT NULL)');
    $stmt = $db->prepare('INSERT INTO notes (body) VALUES (:b)');
    $stmt->bindValue(':b', (string)($args['body'] ?? ''), SQLITE3_TEXT);
    $stmt->execute();
    $count = $db->querySingle('SELECT COUNT(*) FROM notes');
    return ['ok' => true, 'count' => (int)$count];
});
$view->bind('bailout', function () {
    exit(42);
});
$view->run();
)PHP");

    _putenv_s("TRIAD_DATA_DIR", data_dir.string().c_str());
    auto ext_dir = (argc > 0 && argv[0] ? std::filesystem::absolute(argv[0]).parent_path() : std::filesystem::current_path()) / "ext";
    if (!std::getenv("TRIAD_PHP_EXT_DIR")) {
        _putenv_s("TRIAD_PHP_EXT_DIR", ext_dir.string().c_str());
    }

    triad::Engine engine("https://app.example/");
    HeadlessView view;
    triad::RuntimeHost runtime(engine);
    triad::PhpHost php(engine, view, app_dir.string(), data_dir.string());
    triad::PluginRegistry plugins;
    triad::register_windows_v1_plugins(plugins);

    std::mutex mtx;
    std::condition_variable cv;
    std::map<std::string, triad::Message> replies;

    auto send_and_wait = [&](const std::string& id, const std::string& method, const triad::json& payload = triad::json::object()) -> triad::Message {
        triad::Message m;
        m.id = id;
        m.from = triad::Endpoint::Ui;
        m.to = triad::Endpoint::Runtime;
        m.kind = triad::MessageKind::Request;
        m.method = method;
        m.payload = payload;
        engine.post_to_runtime(std::move(m));

        std::unique_lock<std::mutex> lock(mtx);
        cv.wait_for(lock, std::chrono::seconds(5), [&] { return replies.count(id) > 0; });
        return replies.at(id);
    };

    engine.set_runtime_sender([&](triad::Message m) { runtime.enqueue(std::move(m)); });
    engine.set_php_sender([&](triad::Message m) { php.enqueue(std::move(m)); });
    engine.set_device_sender([&](triad::Message m) {
        std::string id = m.id, method = m.method;
        plugins.dispatch(method, m.payload, [&](const triad::json& res, const triad::json& err) {
            triad::Message r;
            r.id = id; r.from = triad::Endpoint::Device; r.to = triad::Endpoint::Runtime;
            r.kind = triad::MessageKind::Response; r.method = method;
            r.payload = res; r.error = err;
            engine.post_to_runtime(std::move(r));
        });
    });
    engine.set_ui_sender([&](triad::Message m) {
        if (m.kind == triad::MessageKind::Response) {
            std::lock_guard<std::mutex> lock(mtx);
            replies[m.id] = std::move(m);
            cv.notify_all();
        }
    });

    runtime.start();
    php.start();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    // 1. deviceInfo.get
    auto r1 = send_and_wait("t1", "device.deviceInfo.get");
    if (!r1.error.is_null() || r1.payload["platform"] != "windows") {
        std::fprintf(stderr, "FAIL deviceInfo.get: %s\n", triad::message_to_json(r1).dump().c_str());
        return 1;
    }
    std::printf("PASS 1: deviceInfo.get -> %s\n", r1.payload.dump().c_str());

    // 2. openUrl scheme security check (must reject javascript:)
    auto r2 = send_and_wait("t2", "device.openUrl.open", {{"url", "javascript:alert(1)"}});
    if (r2.error.is_null() || r2.error["code"] != "DISALLOWED_SCHEME") {
        std::fprintf(stderr, "FAIL openUrl security check: %s\n", triad::message_to_json(r2).dump().c_str());
        return 2;
    }
    std::printf("PASS 2: openUrl rejected javascript: scheme (%s)\n", r2.error["code"].get<std::string>().c_str());

    // 3. clipboard write + read
    auto r3w = send_and_wait("t3w", "device.clipboard.write", {{"text", "triad-phase3-clip"}});
    auto r3r = send_and_wait("t3r", "device.clipboard.read");
    if (!r3w.error.is_null() || r3r.payload != "triad-phase3-clip") {
        std::fprintf(stderr, "FAIL clipboard roundtrip: %s\n", triad::message_to_json(r3r).dump().c_str());
        return 3;
    }
    std::printf("PASS 3: clipboard write/read roundtrip OK\n");

    // 4. WebView::onRequest
    auto r4 = send_and_wait("t4", "php.__request", {{"path", "/hello"}});
    if (!r4.error.is_null() || r4.payload["status"] != 200 || r4.payload["path"] != "/hello") {
        std::fprintf(stderr, "FAIL onRequest: %s\n", triad::message_to_json(r4).dump().c_str());
        return 4;
    }
    std::printf("PASS 4: WebView::onRequest -> %s\n", r4.payload.dump().c_str());

    // 5. SQLite notes write
    auto r5 = send_and_wait("t5", "php.saveNote", {{"body", "first note"}});
    if (!r5.error.is_null() || r5.payload["ok"] != true || r5.payload["count"] != 1) {
        std::fprintf(stderr, "FAIL SQLite saveNote: %s\n", triad::message_to_json(r5).dump().c_str());
        return 5;
    }
    std::printf("PASS 5: SQLite notes insert -> %s\n", r5.payload.dump().c_str());

    // 6. PHP exit() bailout caught without killing host process
    auto r6 = send_and_wait("t6", "php.bailout");
    if (r6.error.is_null() || r6.error["code"] != "PHP_BAILOUT") {
        std::fprintf(stderr, "FAIL bailout catch: %s\n", triad::message_to_json(r6).dump().c_str());
        return 6;
    }
    std::printf("PASS 6: PHP exit(42) caught safely (%s)\n", r6.error["code"].get<std::string>().c_str());

    engine.request_shutdown();
    php.stop();
    runtime.stop();
    std::filesystem::remove_all(tmp);
    std::printf("ALL PHASE 3 CHECKS PASSED!\n");
    return 0;
}

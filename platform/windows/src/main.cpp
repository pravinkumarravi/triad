#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "triad/engine.hpp"
#include "triad/php_host.hpp"
#include "triad/runtime.hpp"
#include "triad/windows_view.hpp"

namespace {

std::string read_file_text(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return "";
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path app_dir;
    if (argc >= 2) {
        app_dir = std::filesystem::absolute(argv[1]);
    } else {
        app_dir = std::filesystem::current_path() / "templates" / "hello" / "app";
    }
    std::filesystem::path public_dir = app_dir / "public";
    std::filesystem::path data_dir = std::filesystem::temp_directory_path() / "triad-data";
    std::filesystem::create_directories(data_dir);

    const std::string app_origin = "https://app.example/";

    triad::Engine engine(app_origin);
    triad::WindowsView view;
    triad::RuntimeHost runtime(engine);
    triad::PhpHost php(engine, view, app_dir.string(), data_dir.string());

    engine.set_runtime_sender([&runtime](triad::Message msg) {
        runtime.enqueue(std::move(msg));
    });
    engine.set_php_sender([&php](triad::Message msg) {
        php.enqueue(std::move(msg));
    });
    engine.set_ui_sender([&view](triad::Message msg) {
        std::string payload = triad::message_to_json(msg).dump();
        view.dispatch([&view, payload]() {
            view.eval("window.__triadOnMessage && window.__triadOnMessage(" + payload + ");");
        });
    });

    view.set_message_handler([&engine](const std::string& raw, const std::string& origin) {
        engine.on_ui_bridge_message(raw, origin);
    });
    view.set_close_handler([&]() {
        std::fprintf(stderr, "[main] close_handler: request_shutdown\n"); std::fflush(stderr);
        engine.request_shutdown();
        std::fprintf(stderr, "[main] close_handler: php.stop\n"); std::fflush(stderr);
        php.stop();
        std::fprintf(stderr, "[main] close_handler: runtime.stop\n"); std::fflush(stderr);
        runtime.stop();
        std::fprintf(stderr, "[main] close_handler: done\n"); std::fflush(stderr);
    });

    std::fprintf(stderr, "[main] 1: view.create\n"); std::fflush(stderr);
    if (!view.create("Triad", 900, 600, true, public_dir.string(), app_origin)) {
        return 1;
    }
    std::fprintf(stderr, "[main] 2: view.create OK\n"); std::fflush(stderr);

    // Load and inject js-sdk/triad.js before page scripts run.
    std::filesystem::path sdk_path = app_dir.parent_path().parent_path().parent_path() / "js-sdk" / "triad.js";
    std::string sdk_js = read_file_text(sdk_path);
    if (sdk_js.empty()) {
        std::filesystem::path exe_dir = std::filesystem::absolute(argv[0]).parent_path();
        sdk_js = read_file_text(exe_dir / "triad.js");
    }
    if (!sdk_js.empty()) {
        view.inject_script(sdk_js);
    } else {
        std::fprintf(stderr, "[triad-windows] WARNING: triad.js not found\n");
    }

    std::fprintf(stderr, "[main] 3: runtime.start\n"); std::fflush(stderr);
    runtime.set_bridge_script((app_dir / "bridge.js").string());
    runtime.start();
    std::fprintf(stderr, "[main] 4: php.start\n"); std::fflush(stderr);
    php.start();

    std::fprintf(stderr, "[main] 5: view.run\n"); std::fflush(stderr);
    // Main thread: UI only (blocks until window close, never waits for PHP or JS).
    view.run();

    // Guaranteed clean shutdown order (also idempotent if close_handler already ran).
    engine.request_shutdown();
    php.stop();
    runtime.stop();

    std::fprintf(stderr, "[triad-windows] Clean exit.\n");
    return 0;
}

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "triad/engine.hpp"
#include "triad/php_host.hpp"
#include "triad/plugin.hpp"
#include "triad/runtime.hpp"
#include "triad/windows_view.hpp"
#include "windows_plugins.hpp"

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
    _putenv_s("TRIAD_DATA_DIR", data_dir.string().c_str());

    const std::string app_origin = "https://app.example/";

    triad::Engine engine(app_origin);
    triad::WindowsView view;
    triad::RuntimeHost runtime(engine);
    triad::PhpHost php(engine, view, app_dir.string(), data_dir.string());
    triad::PluginRegistry plugins;
    triad::register_windows_v1_plugins(plugins);

    plugins.set_event_emitter([&engine](const std::string& event, const triad::json& payload) {
        triad::Message evt;
        evt.id = "dev_evt";
        evt.from = triad::Endpoint::Device;
        evt.to = triad::Endpoint::Runtime;
        evt.kind = triad::MessageKind::Event;
        evt.method = event;
        evt.payload = payload;
        engine.post_to_runtime(std::move(evt));
    });

    engine.set_runtime_sender([&runtime](triad::Message msg) {
        runtime.enqueue(std::move(msg));
    });
    engine.set_php_sender([&php](triad::Message msg) {
        php.enqueue(std::move(msg));
    });
    engine.set_device_sender([&plugins, &engine](triad::Message msg) {
        std::string id = msg.id;
        std::string method = msg.method;
        plugins.dispatch(method, msg.payload, [&engine, id, method](const triad::json& result, const triad::json& error) {
            triad::Message reply;
            reply.id = id;
            reply.from = triad::Endpoint::Device;
            reply.to = triad::Endpoint::Runtime;
            reply.kind = triad::MessageKind::Response;
            reply.method = method;
            reply.payload = result;
            reply.error = error;
            engine.post_to_runtime(std::move(reply));
        });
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

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include "triad/engine.hpp"
#include "triad/plugin.hpp"
#include "triad/runtime.hpp"
#include "windows_plugins.hpp"

namespace {

void close_dialog_by_title(const wchar_t* title, int cmd_id, std::atomic<bool>& seen) {
    for (int i = 0; i < 100; ++i) {
        HWND hwnd = FindWindowW(nullptr, title);
        if (hwnd) {
            seen.store(true);
            Sleep(150);
            HWND btn = GetDlgItem(hwnd, cmd_id);
            if (btn) {
                PostMessageW(btn, BM_CLICK, 0, 0);
            } else {
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
            return;
        }
        Sleep(50);
    }
}

} // namespace

int main() {
    triad::Engine engine("https://app.example/");
    triad::RuntimeHost runtime(engine);
    triad::PluginRegistry plugins;
    triad::register_windows_v1_plugins(plugins);

    std::mutex mtx;
    std::condition_variable cv;
    std::map<std::string, triad::Message> replies;

    engine.set_runtime_sender([&](triad::Message m) { runtime.enqueue(std::move(m)); });
    engine.set_device_sender([&](triad::Message m) {
        std::string id = m.id, method = m.method;
        // Dispatch plugin call on a worker thread so Runtime thread never blocks on modal Win32 dialogs.
        std::thread([&, id, method, payload = m.payload]() {
            plugins.dispatch(method, payload, [&, id, method](const triad::json& res, const triad::json& err) {
                triad::Message r;
                r.id = id; r.from = triad::Endpoint::Device; r.to = triad::Endpoint::Runtime;
                r.kind = triad::MessageKind::Response; r.method = method;
                r.payload = res; r.error = err;
                engine.post_to_runtime(std::move(r));
            });
        }).detach();
    });
    engine.set_ui_sender([&](triad::Message m) {
        if (m.kind == triad::MessageKind::Response) {
            std::lock_guard<std::mutex> lock(mtx);
            replies[m.id] = std::move(m);
            cv.notify_all();
        }
    });

    auto send_and_wait = [&](const std::string& id, const std::string& method, const triad::json& payload) -> triad::Message {
        triad::Message m;
        m.id = id;
        m.from = triad::Endpoint::Ui;
        m.to = triad::Endpoint::Runtime;
        m.kind = triad::MessageKind::Request;
        m.method = method;
        m.payload = payload;
        engine.post_to_runtime(std::move(m));

        std::unique_lock<std::mutex> lock(mtx);
        bool ok = cv.wait_for(lock, std::chrono::seconds(10), [&] { return replies.count(id) > 0; });
        if (!ok) {
            triad::Message err;
            err.error = triad::json{{"code", "WAIT_TIMEOUT"}, {"message", method}};
            return err;
        }
        return replies.at(id);
    };

    runtime.start();

    // 1. dialog.alert
    {
        std::atomic<bool> seen{false};
        std::thread closer([&] { close_dialog_by_title(L"TriadVerifyAlert", IDOK, seen); });
        auto r = send_and_wait("u1", "device.dialog.alert", {{"title", "TriadVerifyAlert"}, {"message", "Phase 3 alert verification"}});
        closer.join();
        if (!seen.load() || !r.error.is_null() || r.payload != true) {
            std::fprintf(stderr, "FAIL dialog.alert seen=%d resp=%s\n", seen.load(), triad::message_to_json(r).dump().c_str());
            return 1;
        }
        std::printf("PASS 1: dialog.alert opened, displayed, clicked OK -> %s\n", r.payload.dump().c_str());
    }

    // 2. dialog.confirm (Yes -> true)
    {
        std::atomic<bool> seen{false};
        std::thread closer([&] { close_dialog_by_title(L"TriadVerifyConfirmYes", IDYES, seen); });
        auto r = send_and_wait("u2", "device.dialog.confirm", {{"title", "TriadVerifyConfirmYes"}, {"message", "Confirm YES?"}});
        closer.join();
        if (!seen.load() || !r.error.is_null() || r.payload != true) {
            std::fprintf(stderr, "FAIL dialog.confirm(YES) seen=%d resp=%s\n", seen.load(), triad::message_to_json(r).dump().c_str());
            return 2;
        }
        std::printf("PASS 2: dialog.confirm (YES) opened, clicked IDYES -> %s\n", r.payload.dump().c_str());
    }

    // 3. dialog.confirm (No -> false)
    {
        std::atomic<bool> seen{false};
        std::thread closer([&] { close_dialog_by_title(L"TriadVerifyConfirmNo", IDNO, seen); });
        auto r = send_and_wait("u3", "device.dialog.confirm", {{"title", "TriadVerifyConfirmNo"}, {"message", "Confirm NO?"}});
        closer.join();
        if (!seen.load() || !r.error.is_null() || r.payload != false) {
            std::fprintf(stderr, "FAIL dialog.confirm(NO) seen=%d resp=%s\n", seen.load(), triad::message_to_json(r).dump().c_str());
            return 3;
        }
        std::printf("PASS 3: dialog.confirm (NO) opened, clicked IDNO -> %s\n", r.payload.dump().c_str());
    }

    // 4. filePicker.open (cancel -> {cancelled:true, path:null})
    {
        std::atomic<bool> seen{false};
        std::thread closer([&] { close_dialog_by_title(L"TriadVerifyFilePicker", IDCANCEL, seen); });
        auto r = send_and_wait("u4", "device.filePicker.open", {{"title", "TriadVerifyFilePicker"}, {"type", "image"}});
        closer.join();
        if (!seen.load() || !r.error.is_null() || r.payload["cancelled"] != true || !r.payload["path"].is_null()) {
            std::fprintf(stderr, "FAIL filePicker.open seen=%d resp=%s\n", seen.load(), triad::message_to_json(r).dump().c_str());
            return 4;
        }
        std::printf("PASS 4: filePicker.open opened, cancelled cleanly -> %s\n", r.payload.dump().c_str());
    }

    // 5. notification.show
    {
        auto r = send_and_wait("u5", "device.notification.show", {{"title", "Triad Verify"}, {"body", "Notification check"}});
        if (!r.error.is_null() || r.payload != true) {
            std::fprintf(stderr, "FAIL notification.show resp=%s\n", triad::message_to_json(r).dump().c_str());
            return 5;
        }
        std::printf("PASS 5: notification.show returned -> %s\n", r.payload.dump().c_str());
    }

    engine.request_shutdown();
    runtime.stop();
    std::printf("ALL 4 INTERACTIVE PLUGIN CHECKS PASSED!\n");
    return 0;
}

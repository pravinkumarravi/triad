#include <jni.h>
#include <android/log.h>

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>

#include "android_plugins.hpp"
#include "triad/engine.hpp"
#include "triad/php_host.hpp"
#include "triad/platform_view.hpp"
#include "triad/plugin.hpp"
#include "triad/runtime.hpp"

#define LOG_TAG "TriadAndroid"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

JavaVM* g_jvm = nullptr;
std::mutex g_view_mutex;
jobject g_activity_ref = nullptr;
jmethodID g_mid_set_title = nullptr;
jmethodID g_mid_navigate = nullptr;
jmethodID g_mid_set_html = nullptr;
jmethodID g_mid_eval = nullptr;
jmethodID g_mid_close = nullptr;
jmethodID g_mid_invoke_plugin = nullptr;

std::mutex g_plugin_mutex;
std::map<std::string, triad::PluginCallback> g_pending_plugins;

// RAII helper: ensures every native thread attaches to the JVM before calling Java (AGENTS.md rule).
class JniEnvScope {
public:
    JniEnvScope() {
        if (!g_jvm) return;
        jint status = g_jvm->GetEnv(reinterpret_cast<void**>(&env_), JNI_VERSION_1_6);
        if (status == JNI_EDETACHED) {
            if (g_jvm->AttachCurrentThread(&env_, nullptr) == JNI_OK) {
                attached_ = true;
            } else {
                env_ = nullptr;
            }
        }
    }
    ~JniEnvScope() {
        if (attached_ && g_jvm) {
            g_jvm->DetachCurrentThread();
        }
    }
    JNIEnv* get() const { return env_; }
    explicit operator bool() const { return env_ != nullptr; }

private:
    JNIEnv* env_ = nullptr;
    bool attached_ = false;
};

void call_java_string(jmethodID mid, const std::string& s) {
    JniEnvScope env;
    if (!env || !mid) return;
    std::lock_guard<std::mutex> lock(g_view_mutex);
    if (!g_activity_ref) return;
    jstring js = env.get()->NewStringUTF(s.c_str());
    env.get()->CallVoidMethod(g_activity_ref, mid, js);
    env.get()->DeleteLocalRef(js);
}

void invoke_java_plugin(const std::string& req_id,
                        const std::string& plugin,
                        const std::string& method,
                        const triad::json& args,
                        triad::PluginCallback cb) {
    {
        std::lock_guard<std::mutex> lock(g_plugin_mutex);
        g_pending_plugins[req_id] = std::move(cb);
    }

    JniEnvScope env;
    std::lock_guard<std::mutex> vlock(g_view_mutex);
    if (!env || !g_mid_invoke_plugin || !g_activity_ref) {
        triad::PluginCallback fail_cb;
        {
            std::lock_guard<std::mutex> lock(g_plugin_mutex);
            auto it = g_pending_plugins.find(req_id);
            if (it != g_pending_plugins.end()) {
                fail_cb = std::move(it->second);
                g_pending_plugins.erase(it);
            }
        }
        if (fail_cb) {
            fail_cb(nullptr, triad::json{{"code", "ACTIVITY_DETACHED"}, {"message", "Android Activity is not attached"}});
        }
        return;
    }

    jstring j_id = env.get()->NewStringUTF(req_id.c_str());
    jstring j_plugin = env.get()->NewStringUTF(plugin.c_str());
    jstring j_method = env.get()->NewStringUTF(method.c_str());
    std::string args_str = args.dump();
    jstring j_args = env.get()->NewStringUTF(args_str.c_str());

    env.get()->CallVoidMethod(g_activity_ref, g_mid_invoke_plugin, j_id, j_plugin, j_method, j_args);

    env.get()->DeleteLocalRef(j_id);
    env.get()->DeleteLocalRef(j_plugin);
    env.get()->DeleteLocalRef(j_method);
    env.get()->DeleteLocalRef(j_args);
}

class AndroidView final : public triad::IPlatformView {
public:
    bool create(const std::string&, int, int, bool, const std::string&, const std::string&) override { return true; }
    void set_title(const std::string& title) override { call_java_string(g_mid_set_title, title); }
    void set_size(int, int, triad::SizeHint) override { /* no-op on mobile per SPEC.md */ }
    void navigate(const std::string& url) override { call_java_string(g_mid_navigate, url); }
    void set_html(const std::string& html) override { call_java_string(g_mid_set_html, html); }
    void eval(const std::string& js) override { call_java_string(g_mid_eval, js); }
    void inject_script(const std::string&) override {}
    void dispatch(std::function<void()> fn) override {
        if (fn) fn();
    }
    void close() override {
        JniEnvScope env;
        if (!env || !g_mid_close) return;
        std::lock_guard<std::mutex> lock(g_view_mutex);
        if (g_activity_ref) {
            env.get()->CallVoidMethod(g_activity_ref, g_mid_close);
        }
    }
    void set_message_handler(triad::BridgeMessageHandler handler) override { msg_handler_ = std::move(handler); }
    void set_close_handler(triad::CloseHandler handler) override { close_handler_ = std::move(handler); }
    void run() override {}

    void deliver_bridge_message(const std::string& raw, const std::string& origin) {
        if (msg_handler_) msg_handler_(raw, origin);
    }

private:
    triad::BridgeMessageHandler msg_handler_;
    triad::CloseHandler close_handler_;
};

// Process-scoped runtime state so it SURVIVES Activity recreation / screen rotation.
struct TriadState {
    std::unique_ptr<triad::Engine> engine;
    std::unique_ptr<AndroidView> view;
    std::unique_ptr<triad::RuntimeHost> runtime;
    std::unique_ptr<triad::PhpHost> php;
    std::unique_ptr<triad::PluginRegistry> plugins;
    std::atomic<bool> started{false};
};

TriadState g_state;

} // namespace

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    g_jvm = vm;
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_triad_app_MainActivity_nativeAttachView(JNIEnv* env, jobject activity) {
    std::lock_guard<std::mutex> lock(g_view_mutex);
    if (g_activity_ref) {
        env->DeleteGlobalRef(g_activity_ref);
    }
    g_activity_ref = env->NewGlobalRef(activity);

    jclass cls = env->GetObjectClass(activity);
    g_mid_set_title     = env->GetMethodID(cls, "onSetTitle", "(Ljava/lang/String;)V");
    g_mid_navigate      = env->GetMethodID(cls, "onNavigate", "(Ljava/lang/String;)V");
    g_mid_set_html      = env->GetMethodID(cls, "onSetHtml", "(Ljava/lang/String;)V");
    g_mid_eval          = env->GetMethodID(cls, "onEval", "(Ljava/lang/String;)V");
    g_mid_close         = env->GetMethodID(cls, "onClose", "()V");
    g_mid_invoke_plugin = env->GetMethodID(
        cls,
        "onInvokePlugin",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");
    env->DeleteLocalRef(cls);
    LOGI("Activity view attached (runtime survives rotation)");
}

extern "C" JNIEXPORT void JNICALL
Java_dev_triad_app_MainActivity_nativeDetachView(JNIEnv* env, jobject activity) {
    std::lock_guard<std::mutex> lock(g_view_mutex);
    if (g_activity_ref && env->IsSameObject(g_activity_ref, activity)) {
        env->DeleteGlobalRef(g_activity_ref);
        g_activity_ref = nullptr;
        LOGI("Activity view detached (runtime kept alive)");
    } else {
        LOGI("Ignoring stale detach from superseded Activity");
    }
}

extern "C" JNIEXPORT void JNICALL
Java_dev_triad_app_MainActivity_nativeStart(JNIEnv* env, jobject, jstring j_app_dir, jstring j_data_dir) {
    if (g_state.started.exchange(true)) {
        LOGI("Runtime already running (surviving Activity recreation)");
        if (g_state.view) {
            g_state.view->navigate("https://app.example/index.html");
        }
        return;
    }

    const char* app_c = env->GetStringUTFChars(j_app_dir, nullptr);
    const char* data_c = env->GetStringUTFChars(j_data_dir, nullptr);
    std::string app_dir(app_c ? app_c : "");
    std::string data_dir(data_c ? data_c : "");
    if (app_c) env->ReleaseStringUTFChars(j_app_dir, app_c);
    if (data_c) env->ReleaseStringUTFChars(j_data_dir, data_c);

    setenv("TRIAD_DATA_DIR", data_dir.c_str(), 1);

    g_state.engine = std::make_unique<triad::Engine>("https://app.example/");
    g_state.view = std::make_unique<AndroidView>();
    g_state.runtime = std::make_unique<triad::RuntimeHost>(*g_state.engine);
    g_state.php = std::make_unique<triad::PhpHost>(*g_state.engine, *g_state.view, app_dir, data_dir);
    g_state.plugins = std::make_unique<triad::PluginRegistry>();
    triad::register_android_v1_plugins(*g_state.plugins, invoke_java_plugin);

    g_state.plugins->set_event_emitter([](const std::string& event, const triad::json& payload) {
        triad::Message evt;
        evt.id = "dev_evt";
        evt.from = triad::Endpoint::Device;
        evt.to = triad::Endpoint::Runtime;
        evt.kind = triad::MessageKind::Event;
        evt.method = event;
        evt.payload = payload;
        g_state.engine->post_to_runtime(std::move(evt));
    });

    g_state.engine->set_runtime_sender([](triad::Message m) {
        g_state.runtime->enqueue(std::move(m));
    });
    g_state.engine->set_php_sender([](triad::Message m) {
        g_state.php->enqueue(std::move(m));
    });
    g_state.engine->set_device_sender([](triad::Message m) {
        std::string id = m.id;
        std::string method = m.method;
        g_state.plugins->dispatch(method, m.payload, [id, method](const triad::json& result, const triad::json& error) {
            triad::Message reply;
            reply.id = id;
            reply.from = triad::Endpoint::Device;
            reply.to = triad::Endpoint::Runtime;
            reply.kind = triad::MessageKind::Response;
            reply.method = method;
            reply.payload = result;
            reply.error = error;
            g_state.engine->post_to_runtime(std::move(reply));
        });
    });
    g_state.engine->set_ui_sender([](triad::Message m) {
        std::string payload = triad::message_to_json(m).dump();
        g_state.view->eval("window.__triadOnMessage && window.__triadOnMessage(" + payload + ");");
    });
    g_state.view->set_message_handler([](const std::string& raw, const std::string& origin) {
        g_state.engine->on_ui_bridge_message(raw, origin);
    });

    g_state.runtime->set_bridge_script(app_dir + "/bridge.js");
    g_state.runtime->start();
    g_state.php->start();
    LOGI("Triad Android runtime started with 6 v1 plugins: app=%s data=%s", app_dir.c_str(), data_dir.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_dev_triad_app_MainActivity_nativeOnPluginResult(
    JNIEnv* env, jobject, jstring j_req_id, jstring j_result_json, jstring j_error_json) {
    const char* id_c = env->GetStringUTFChars(j_req_id, nullptr);
    std::string req_id(id_c ? id_c : "");
    if (id_c) env->ReleaseStringUTFChars(j_req_id, id_c);

    triad::json result = nullptr;
    triad::json error = nullptr;

    if (j_result_json) {
        const char* r_c = env->GetStringUTFChars(j_result_json, nullptr);
        if (r_c) {
            auto parsed = triad::json::parse(r_c, nullptr, false);
            if (!parsed.is_discarded()) result = std::move(parsed);
            env->ReleaseStringUTFChars(j_result_json, r_c);
        }
    }
    if (j_error_json) {
        const char* e_c = env->GetStringUTFChars(j_error_json, nullptr);
        if (e_c) {
            auto parsed = triad::json::parse(e_c, nullptr, false);
            if (!parsed.is_discarded()) error = std::move(parsed);
            env->ReleaseStringUTFChars(j_error_json, e_c);
        }
    }

    triad::PluginCallback cb;
    {
        std::lock_guard<std::mutex> lock(g_plugin_mutex);
        auto it = g_pending_plugins.find(req_id);
        if (it != g_pending_plugins.end()) {
            cb = std::move(it->second);
            g_pending_plugins.erase(it);
        }
    }
    if (cb) {
        cb(result, error);
    }
}

extern "C" JNIEXPORT void JNICALL
Java_dev_triad_app_MainActivity_nativeOnBridgeMessage(JNIEnv* env, jobject, jstring j_raw, jstring j_origin) {
    if (!g_state.view) return;
    const char* raw_c = env->GetStringUTFChars(j_raw, nullptr);
    const char* origin_c = env->GetStringUTFChars(j_origin, nullptr);
    std::string raw(raw_c ? raw_c : "");
    std::string origin(origin_c ? origin_c : "");
    if (raw_c) env->ReleaseStringUTFChars(j_raw, raw_c);
    if (origin_c) env->ReleaseStringUTFChars(j_origin, origin_c);
    g_state.view->deliver_bridge_message(raw, origin);
}

extern "C" JNIEXPORT void JNICALL
Java_dev_triad_app_MainActivity_nativeOnLifecycleEvent(JNIEnv* env, jobject, jstring j_event) {
    const char* ev_c = env->GetStringUTFChars(j_event, nullptr);
    std::string ev(ev_c ? ev_c : "");
    if (ev_c) env->ReleaseStringUTFChars(j_event, ev_c);
    LOGI("Lifecycle event: %s", ev.c_str());
    if (g_state.engine) {
        triad::Message m;
        m.id = "lc_" + ev;
        m.from = triad::Endpoint::Ui;
        m.to = triad::Endpoint::Runtime;
        m.kind = triad::MessageKind::Event;
        m.method = ev;
        m.payload = triad::json::object();
        g_state.engine->post_to_runtime(std::move(m));
    }
}

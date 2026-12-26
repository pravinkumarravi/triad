#include "triad/runtime.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <uv.h>
#include <quickjs.h>

namespace triad {

namespace {

struct TimerEntry {
    RuntimeHost* host = nullptr;
    JSContext* ctx = nullptr;
    uint64_t timer_id = 0;
    uv_timer_t handle{};
    bool closed = false;
};

// Runtime-thread-only map (no mutex needed; touched solely on the Runtime thread).
thread_local std::map<uint64_t, TimerEntry*> tl_timers;
thread_local uint64_t tl_next_timer_id = 1;
thread_local uv_loop_t* tl_loop = nullptr;
thread_local RuntimeHost* tl_host = nullptr;

static const char* kTriadCoreRuntimeJs = R"JS(
(function () {
  'use strict';

  const routes = new Map();
  const pendingPhp = new Map();
  const pendingDevice = new Map();
  const deviceListeners = new Map();
  const jsTimers = new Map();
  let nextInternalId = 1;

  // Timer bridge backed by libuv uv_timer_t
  globalThis.__triadOnTimer = function (tid) {
    const fn = jsTimers.get(tid);
    if (!fn) return;
    jsTimers.delete(tid);
    fn();
  };

  function startTimer(ms, fn) {
    const tid = __triadScheduleTimer(Math.max(0, Number(ms) || 0));
    jsTimers.set(tid, fn);
    return tid;
  }

  function cancelTimer(tid) {
    if (tid == null) return;
    if (jsTimers.has(tid)) {
      jsTimers.delete(tid);
      __triadCancelTimer(tid);
    }
  }

  function sendToUiResponse(id, method, payload, error) {
    __triadSendToUi(JSON.stringify({
      id: id,
      from: 'runtime',
      to: 'ui',
      kind: 'response',
      method: method,
      payload: payload === undefined ? null : payload,
      error: error === undefined ? null : error
    }));
  }

  function callPhpInternal(phpMethod, payload, timeoutMs) {
    const id = 'rt_php_' + (nextInternalId++);
    const limit = typeof timeoutMs === 'number' && timeoutMs > 0 ? timeoutMs : 30000;

    return new Promise((resolve, reject) => {
      const tid = startTimer(limit, () => {
        if (pendingPhp.has(id)) {
          pendingPhp.delete(id);
          const err = new Error('PHP request timed out after ' + limit + 'ms: ' + phpMethod);
          err.code = 'TIMEOUT';
          reject(err);
        }
      });

      pendingPhp.set(id, { resolve, reject, timerId: tid });
      __triadSendToPhp(JSON.stringify({
        id: id,
        from: 'runtime',
        to: 'php',
        kind: 'request',
        method: phpMethod,
        payload: payload === undefined ? {} : payload,
        error: null
      }));
    });
  }

  const phpProxy = new Proxy({}, {
    get(_, prop) {
      if (typeof prop !== 'string') return undefined;
      return (args, opts) => callPhpInternal(prop, args, opts && opts.timeoutMs);
    }
  });

  function callDeviceInternal(fullMethod, payload, timeoutMs) {
    const id = 'rt_dev_' + (nextInternalId++);
    const limit = typeof timeoutMs === 'number' && timeoutMs > 0 ? timeoutMs : 30000;

    return new Promise((resolve, reject) => {
      const tid = startTimer(limit, () => {
        if (pendingDevice.has(id)) {
          pendingDevice.delete(id);
          const err = new Error('Device request timed out after ' + limit + 'ms: ' + fullMethod);
          err.code = 'TIMEOUT';
          reject(err);
        }
      });

      pendingDevice.set(id, { resolve, reject, timerId: tid });
      __triadSendToDevice(JSON.stringify({
        id: id,
        from: 'runtime',
        to: 'device',
        kind: 'request',
        method: fullMethod,
        payload: payload === undefined ? {} : payload,
        error: null
      }));
    });
  }

  const deviceProxy = new Proxy({
    on(event, fn) {
      if (typeof fn !== 'function') return;
      if (!deviceListeners.has(event)) deviceListeners.set(event, []);
      deviceListeners.get(event).push(fn);
    }
  }, {
    get(target, prop) {
      if (prop in target) return target[prop];
      if (typeof prop !== 'string') return undefined;
      return new Proxy({}, {
        get(_, method) {
          if (typeof method !== 'string') return undefined;
          return (args, opts) => callDeviceInternal(prop + '.' + method, args, opts && opts.timeoutMs);
        }
      });
    }
  });

  const uiApi = {
    emit(event, payload) {
      __triadSendToUi(JSON.stringify({
        id: 'evt_' + (nextInternalId++),
        from: 'runtime',
        to: 'ui',
        kind: 'event',
        method: event,
        payload: payload === undefined ? null : payload,
        error: null
      }));
    }
  };

  function route(name, handler) {
    if (typeof name !== 'string' || !name) {
      throw new TypeError('route name must be a non-empty string');
    }
    if (typeof handler !== 'function') {
      throw new TypeError('route handler must be a function');
    }
    routes.set(name, handler);
  }

  // Expose internal API for the ES module 'triad'
  globalThis.__triadModuleExports = {
    route,
    php: phpProxy,
    device: deviceProxy,
    ui: uiApi
  };

  globalThis.__triadRouter = {
    onMessage(raw) {
      let msg;
      try {
        msg = JSON.parse(raw);
      } catch (e) {
        return;
      }

      if (msg.kind === 'request' && msg.from === 'ui') {
        const method = msg.method || '';
        const payload = msg.payload === undefined ? {} : msg.payload;
        const timeoutMs = (typeof msg.timeout_ms === 'number' && msg.timeout_ms > 0) ? msg.timeout_ms : 30000;

        // 1. Custom route registered in app/bridge.js
        if (routes.has(method)) {
          const handler = routes.get(method);
          let settled = false;
          const tid = startTimer(timeoutMs, () => {
            if (!settled) {
              settled = true;
              sendToUiResponse(msg.id, method, null, { code: 'TIMEOUT', message: 'Route timed out: ' + method });
            }
          });
          Promise.resolve()
            .then(() => handler(payload))
            .then((result) => {
              if (!settled) {
                settled = true;
                cancelTimer(tid);
                sendToUiResponse(msg.id, method, result, null);
              }
            })
            .catch((err) => {
              if (!settled) {
                settled = true;
                cancelTimer(tid);
                sendToUiResponse(msg.id, method, null, {
                  code: (err && err.code) || 'ROUTE_ERROR',
                  message: (err && err.message) ? err.message : String(err)
                });
              }
            });
          return;
        }

        // 2. Default route: php.<name>
        if (typeof method === 'string' && method.startsWith('php.')) {
          const phpMethod = method.slice(4);
          callPhpInternal(phpMethod, payload, timeoutMs)
            .then((res) => sendToUiResponse(msg.id, method, res, null))
            .catch((err) => sendToUiResponse(msg.id, method, null, {
              code: (err && err.code) || 'PHP_ERROR',
              message: (err && err.message) ? err.message : String(err)
            }));
          return;
        }

        // 3. Default route: device.<plugin>.<method>
        if (typeof method === 'string' && method.startsWith('device.')) {
          const devMethod = method.slice(7);
          callDeviceInternal(devMethod, payload, timeoutMs)
            .then((res) => sendToUiResponse(msg.id, method, res, null))
            .catch((err) => sendToUiResponse(msg.id, method, null, {
              code: (err && err.code) || 'PLUGIN_ERROR',
              message: (err && err.message) ? err.message : String(err)
            }));
          return;
        }

        // 4. Unknown route: explicit error
        sendToUiResponse(msg.id, method, null, {
          code: 'UNKNOWN_ROUTE',
          message: 'No registered route for ' + method
        });
        return;
      }

      if (msg.kind === 'response' && msg.from === 'php') {
        const entry = pendingPhp.get(msg.id);
        if (!entry) return;
        pendingPhp.delete(msg.id);
        cancelTimer(entry.timerId);
        if (msg.error) {
          const err = new Error(msg.error.message || String(msg.error));
          err.code = msg.error.code || 'PHP_ERROR';
          entry.reject(err);
        } else {
          entry.resolve(msg.payload);
        }
        return;
      }

      if (msg.kind === 'response' && msg.from === 'device') {
        const entry = pendingDevice.get(msg.id);
        if (!entry) return;
        pendingDevice.delete(msg.id);
        cancelTimer(entry.timerId);
        if (msg.error) {
          const err = new Error(msg.error.message || String(msg.error));
          err.code = msg.error.code || 'PLUGIN_ERROR';
          entry.reject(err);
        } else {
          entry.resolve(msg.payload);
        }
        return;
      }

      if (msg.kind === 'event' && msg.from === 'php') {
        uiApi.emit(msg.method, msg.payload);
        return;
      }

      if (msg.kind === 'event' && msg.from === 'device') {
        const list = deviceListeners.get(msg.method);
        if (list) {
          for (const fn of list) {
            try { fn(msg.payload); } catch (e) { /* logged by runtime */ }
          }
        }
      }
    }
  };
})();
)JS";

static const char* kTriadEsModuleSource = R"JS(
const m = globalThis.__triadModuleExports;
export const route = m.route;
export const php = m.php;
export const device = m.device;
export const ui = m.ui;
export default m;
)JS";

void close_timer_entry(TimerEntry* entry) {
    if (!entry || entry->closed) return;
    entry->closed = true;
    tl_timers.erase(entry->timer_id);
    uv_timer_stop(&entry->handle);
    uv_close(reinterpret_cast<uv_handle_t*>(&entry->handle), [](uv_handle_t* h) {
        delete static_cast<TimerEntry*>(h->data);
    });
}

JSValue js_schedule_timer(JSContext* ctx, JSValueConst /*this_val*/, int argc, JSValueConst* argv) {
    if (argc < 1 || !tl_loop) return JS_NewInt64(ctx, 0);
    int64_t ms = 0;
    JS_ToInt64(ctx, &ms, argv[0]);
    if (ms < 0) ms = 0;

    auto* entry = new TimerEntry();
    entry->host = tl_host;
    entry->ctx = ctx;
    entry->timer_id = tl_next_timer_id++;
    entry->handle.data = entry;

    uv_timer_init(tl_loop, &entry->handle);
    tl_timers[entry->timer_id] = entry;

    uv_timer_start(&entry->handle, [](uv_timer_t* handle) {
        auto* e = static_cast<TimerEntry*>(handle->data);
        if (!e || e->closed) return;
        uint64_t tid = e->timer_id;
        JSContext* c = e->ctx;
        close_timer_entry(e);

        JSValue global = JS_GetGlobalObject(c);
        JSValue fn = JS_GetPropertyStr(c, global, "__triadOnTimer");
        JSValue arg = JS_NewInt64(c, static_cast<int64_t>(tid));
        if (JS_IsFunction(c, fn)) {
            JSValue r = JS_Call(c, fn, global, 1, &arg);
            if (JS_IsException(r)) {
                JSValue ex = JS_GetException(c);
                const char* str = JS_ToCString(c, ex);
                std::fprintf(stderr, "[triad-runtime] Timer callback exception: %s\n", str ? str : "(unknown)");
                if (str) JS_FreeCString(c, str);
                JS_FreeValue(c, ex);
            }
            JS_FreeValue(c, r);
        }
        JS_FreeValue(c, arg);
        JS_FreeValue(c, fn);
        JS_FreeValue(c, global);

        // Drain pending promises after every libuv callback.
        JSRuntime* rt = JS_GetRuntime(c);
        JSContext* job_ctx = nullptr;
        while (JS_ExecutePendingJob(rt, &job_ctx) > 0) {}
    }, static_cast<uint64_t>(ms), 0);

    return JS_NewInt64(ctx, static_cast<int64_t>(entry->timer_id));
}

JSValue js_cancel_timer(JSContext* ctx, JSValueConst /*this_val*/, int argc, JSValueConst* argv) {
    if (argc < 1) return JS_UNDEFINED;
    int64_t tid = 0;
    JS_ToInt64(ctx, &tid, argv[0]);
    auto it = tl_timers.find(static_cast<uint64_t>(tid));
    if (it != tl_timers.end()) {
        close_timer_entry(it->second);
    }
    return JS_UNDEFINED;
}

JSValue js_send_to_php(JSContext* ctx, JSValueConst /*this_val*/, int argc, JSValueConst* argv) {
    if (argc < 1) return JS_UNDEFINED;
    auto* engine = static_cast<Engine*>(JS_GetContextOpaque(ctx));
    const char* raw = JS_ToCString(ctx, argv[0]);
    if (!raw) return JS_UNDEFINED;

    Message msg;
    std::string err;
    if (message_from_json(raw, msg, err)) {
        msg.from = Endpoint::Runtime;
        msg.to = Endpoint::Php;
        engine->post_to_php(std::move(msg));
    } else {
        std::fprintf(stderr, "[triad-runtime] Failed to parse PHP outbound JSON: %s\n", err.c_str());
    }
    JS_FreeCString(ctx, raw);
    return JS_UNDEFINED;
}

JSValue js_send_to_device(JSContext* ctx, JSValueConst /*this_val*/, int argc, JSValueConst* argv) {
    if (argc < 1) return JS_UNDEFINED;
    auto* engine = static_cast<Engine*>(JS_GetContextOpaque(ctx));
    const char* raw = JS_ToCString(ctx, argv[0]);
    if (!raw) return JS_UNDEFINED;

    Message msg;
    std::string err;
    if (message_from_json(raw, msg, err)) {
        msg.from = Endpoint::Runtime;
        msg.to = Endpoint::Device;
        engine->post_to_device(std::move(msg));
    } else {
        std::fprintf(stderr, "[triad-runtime] Failed to parse Device outbound JSON: %s\n", err.c_str());
    }
    JS_FreeCString(ctx, raw);
    return JS_UNDEFINED;
}

JSValue js_send_to_ui(JSContext* ctx, JSValueConst /*this_val*/, int argc, JSValueConst* argv) {
    if (argc < 1) return JS_UNDEFINED;
    auto* engine = static_cast<Engine*>(JS_GetContextOpaque(ctx));
    const char* raw = JS_ToCString(ctx, argv[0]);
    if (!raw) return JS_UNDEFINED;

    Message msg;
    std::string err;
    if (message_from_json(raw, msg, err)) {
        msg.from = Endpoint::Runtime;
        msg.to = Endpoint::Ui;
        engine->post_to_ui(std::move(msg));
    } else {
        std::fprintf(stderr, "[triad-runtime] Failed to parse UI outbound JSON: %s\n", err.c_str());
    }
    JS_FreeCString(ctx, raw);
    return JS_UNDEFINED;
}

JSModuleDef* triad_module_loader(JSContext* ctx, const char* module_name, void* /*opaque*/) {
    if (std::strcmp(module_name, "triad") != 0) {
        JS_ThrowReferenceError(ctx, "Module not found: %s", module_name);
        return nullptr;
    }
    JSValue val = JS_Eval(ctx, kTriadEsModuleSource, std::strlen(kTriadEsModuleSource),
                          "triad", JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(val)) {
        return nullptr;
    }
    auto* m = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(val));
    JS_FreeValue(ctx, val);
    return m;
}

std::string read_file_text(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return "";
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

} // namespace

RuntimeHost::RuntimeHost(Engine& engine)
    : engine_(engine) {}

RuntimeHost::~RuntimeHost() {
    stop();
}

void RuntimeHost::set_bridge_script(std::string path) {
    bridge_script_path_ = std::move(path);
}

void RuntimeHost::start() {
    if (running_.exchange(true)) return;
    stop_requested_.store(false);
    {
        std::lock_guard<std::mutex> lock(init_mutex_);
        initialized_ = false;
    }
    thread_ = std::thread(&RuntimeHost::thread_main, this);

    // Wait briefly until uv_async handles are initialized so immediate enqueue/stop never misses a wake.
    std::unique_lock<std::mutex> lock(init_mutex_);
    init_cv_.wait(lock, [this] { return initialized_; });
}

void RuntimeHost::stop() {
    if (!running_.load()) return;
    stop_requested_.store(true);
    if (stop_handle_) {
        uv_async_send(stop_handle_);
    }
    if (thread_.joinable()) {
        thread_.join();
    }
    running_.store(false);
}

void RuntimeHost::enqueue(Message msg) {
    if (stop_requested_.load()) return;
    inbox_.push(std::move(msg));
    if (wake_handle_) {
        uv_async_send(wake_handle_);
    }
}

void RuntimeHost::drain_jobs() {
    if (!js_rt_) return;
    JSContext* ctx = nullptr;
    for (;;) {
        int ret = JS_ExecutePendingJob(js_rt_, &ctx);
        if (ret == 0) {
            break;
        }
        if (ret < 0 && ctx) {
            JSValue ex = JS_GetException(ctx);
            const char* str = JS_ToCString(ctx, ex);
            std::fprintf(stderr, "[triad-runtime] Unhandled JS job exception: %s\n", str ? str : "(unknown)");
            if (str) JS_FreeCString(ctx, str);
            JS_FreeValue(ctx, ex);
        }
    }
}

bool RuntimeHost::load_bridge_module() {
    if (bridge_script_path_.empty()) return true;
    std::string src = read_file_text(bridge_script_path_);
    if (src.empty()) {
        return true; // optional bridge.js not present
    }
    JSValue res = JS_Eval(js_ctx_, src.c_str(), src.size(), bridge_script_path_.c_str(), JS_EVAL_TYPE_MODULE);
    if (JS_IsException(res)) {
        JSValue ex = JS_GetException(js_ctx_);
        const char* str = JS_ToCString(js_ctx_, ex);
        std::fprintf(stderr, "[triad-runtime] bridge.js error: %s\n", str ? str : "(unknown)");
        if (str) JS_FreeCString(js_ctx_, str);
        JS_FreeValue(js_ctx_, ex);
        JS_FreeValue(js_ctx_, res);
        return false;
    }
    JS_FreeValue(js_ctx_, res);
    drain_jobs();
    return true;
}

void RuntimeHost::dispatch_to_js_router(const Message& msg) {
    json j = message_to_json(msg);
    j["timeout_ms"] = msg.timeout_ms;
    std::string raw = j.dump();

    JSValue global = JS_GetGlobalObject(js_ctx_);
    JSValue router = JS_GetPropertyStr(js_ctx_, global, "__triadRouter");
    JSValue fn = JS_GetPropertyStr(js_ctx_, router, "onMessage");
    JSValue arg = JS_NewStringLen(js_ctx_, raw.c_str(), raw.size());

    if (JS_IsFunction(js_ctx_, fn)) {
        JSValue res = JS_Call(js_ctx_, fn, router, 1, &arg);
        if (JS_IsException(res)) {
            JSValue ex = JS_GetException(js_ctx_);
            const char* str = JS_ToCString(js_ctx_, ex);
            std::fprintf(stderr, "[triad-runtime] Router exception: %s\n", str ? str : "(unknown)");
            if (str) JS_FreeCString(js_ctx_, str);
            JS_FreeValue(js_ctx_, ex);
        }
        JS_FreeValue(js_ctx_, res);
    }

    JS_FreeValue(js_ctx_, arg);
    JS_FreeValue(js_ctx_, fn);
    JS_FreeValue(js_ctx_, router);
    JS_FreeValue(js_ctx_, global);

    drain_jobs();
}

void RuntimeHost::handle_message(const Message& msg) {
    dispatch_to_js_router(msg);
}

void RuntimeHost::drain_inbox() {
    auto items = inbox_.drain();
    for (auto& msg : items) {
        handle_message(msg);
    }
}

void RuntimeHost::thread_main() {
    loop_ = new uv_loop_t{};
    uv_loop_init(loop_);
    tl_loop = loop_;
    tl_host = this;

    wake_handle_ = new uv_async_t{};
    wake_handle_->data = this;
    uv_async_init(loop_, wake_handle_, [](uv_async_t* handle) {
        auto* self = static_cast<RuntimeHost*>(handle->data);
        self->drain_inbox();
        self->drain_jobs();
    });

    stop_handle_ = new uv_async_t{};
    stop_handle_->data = this;
    uv_async_init(loop_, stop_handle_, [](uv_async_t* handle) {
        auto* self = static_cast<RuntimeHost*>(handle->data);
        // Close all active timer handles cleanly before stopping the loop.
        std::vector<TimerEntry*> pending_timers;
        pending_timers.reserve(tl_timers.size());
        for (auto& [_, entry] : tl_timers) {
            pending_timers.push_back(entry);
        }
        for (auto* entry : pending_timers) {
            close_timer_entry(entry);
        }
        if (!uv_is_closing(reinterpret_cast<uv_handle_t*>(self->wake_handle_))) {
            uv_close(reinterpret_cast<uv_handle_t*>(self->wake_handle_), nullptr);
        }
        if (!uv_is_closing(reinterpret_cast<uv_handle_t*>(self->stop_handle_))) {
            uv_close(reinterpret_cast<uv_handle_t*>(self->stop_handle_), nullptr);
        }
        uv_stop(self->loop_);
    });

    js_rt_ = JS_NewRuntime();
    JS_SetModuleLoaderFunc(js_rt_, nullptr, triad_module_loader, nullptr);

    js_ctx_ = JS_NewContext(js_rt_);
    JS_SetContextOpaque(js_ctx_, &engine_);

    JSValue global = JS_GetGlobalObject(js_ctx_);
    JS_SetPropertyStr(js_ctx_, global, "__triadSendToPhp",
                      JS_NewCFunction(js_ctx_, js_send_to_php, "__triadSendToPhp", 1));
    JS_SetPropertyStr(js_ctx_, global, "__triadSendToDevice",
                      JS_NewCFunction(js_ctx_, js_send_to_device, "__triadSendToDevice", 1));
    JS_SetPropertyStr(js_ctx_, global, "__triadSendToUi",
                      JS_NewCFunction(js_ctx_, js_send_to_ui, "__triadSendToUi", 1));
    JS_SetPropertyStr(js_ctx_, global, "__triadScheduleTimer",
                      JS_NewCFunction(js_ctx_, js_schedule_timer, "__triadScheduleTimer", 1));
    JS_SetPropertyStr(js_ctx_, global, "__triadCancelTimer",
                      JS_NewCFunction(js_ctx_, js_cancel_timer, "__triadCancelTimer", 1));
    JS_FreeValue(js_ctx_, global);

    JSValue eval_res = JS_Eval(js_ctx_, kTriadCoreRuntimeJs, std::strlen(kTriadCoreRuntimeJs),
                               "<triad-core-runtime>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(eval_res)) {
        JSValue ex = JS_GetException(js_ctx_);
        const char* str = JS_ToCString(js_ctx_, ex);
        std::fprintf(stderr, "[triad-runtime] Failed to load core runtime: %s\n", str ? str : "(unknown)");
        if (str) JS_FreeCString(js_ctx_, str);
        JS_FreeValue(js_ctx_, ex);
    }
    JS_FreeValue(js_ctx_, eval_res);
    drain_jobs();

    load_bridge_module();

    {
        std::lock_guard<std::mutex> lock(init_mutex_);
        initialized_ = true;
    }
    init_cv_.notify_all();

    // Process any messages queued before init finished.
    drain_inbox();

    if (!stop_requested_.load()) {
        uv_run(loop_, UV_RUN_DEFAULT);
    }

    // Drain any close callbacks cleanly before closing the loop.
    uv_run(loop_, UV_RUN_NOWAIT);
    uv_loop_close(loop_);

    tl_timers.clear();
    tl_loop = nullptr;
    tl_host = nullptr;

    delete wake_handle_;
    wake_handle_ = nullptr;
    delete stop_handle_;
    stop_handle_ = nullptr;
    delete loop_;
    loop_ = nullptr;

    JS_FreeContext(js_ctx_);
    js_ctx_ = nullptr;
    JS_FreeRuntime(js_rt_);
    js_rt_ = nullptr;

    std::fprintf(stderr, "[triad-runtime] Thread exited cleanly.\n");
}

} // namespace triad

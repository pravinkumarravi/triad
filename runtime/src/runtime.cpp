#include "triad/runtime.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <uv.h>
#include <quickjs.h>

namespace triad {

namespace {

static const char* kDefaultRouterJs = R"JS(
globalThis.__triadRouter = (function () {
  function onMessage(raw) {
    let msg;
    try {
      msg = JSON.parse(raw);
    } catch (e) {
      return;
    }

    if (msg.kind === 'request' && msg.from === 'ui') {
      if (typeof msg.method === 'string' && msg.method.startsWith('php.')) {
        const phpMethod = msg.method.slice(4);
        __triadSendToPhp(JSON.stringify({
          id: msg.id,
          from: 'runtime',
          to: 'php',
          kind: 'request',
          method: phpMethod,
          payload: msg.payload ?? {},
          error: null
        }));
        return;
      }

      // Unknown route: respond with explicit error (no silent stubs)
      __triadSendToUi(JSON.stringify({
        id: msg.id,
        from: 'runtime',
        to: 'ui',
        kind: 'response',
        method: msg.method,
        payload: null,
        error: { code: 'UNKNOWN_ROUTE', message: 'No registered route for ' + msg.method }
      }));
      return;
    }

    if (msg.kind === 'response' && msg.from === 'php') {
      __triadSendToUi(JSON.stringify({
        id: msg.id,
        from: 'runtime',
        to: 'ui',
        kind: 'response',
        method: msg.method,
        payload: msg.payload,
        error: msg.error ?? null
      }));
      return;
    }

    if (msg.kind === 'event' && msg.from === 'php') {
      __triadSendToUi(JSON.stringify({
        id: msg.id,
        from: 'runtime',
        to: 'ui',
        kind: 'event',
        method: msg.method,
        payload: msg.payload,
        error: null
      }));
      return;
    }
  }

  return { onMessage };
})();
)JS";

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

} // namespace

RuntimeHost::RuntimeHost(Engine& engine)
    : engine_(engine) {}

RuntimeHost::~RuntimeHost() {
    stop();
}

void RuntimeHost::start() {
    if (running_.exchange(true)) return;
    stop_requested_.store(false);
    thread_ = std::thread(&RuntimeHost::thread_main, this);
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

void RuntimeHost::dispatch_to_js_router(const Message& msg) {
    std::string raw = message_to_json(msg).dump();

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
        if (!uv_is_closing(reinterpret_cast<uv_handle_t*>(self->wake_handle_))) {
            uv_close(reinterpret_cast<uv_handle_t*>(self->wake_handle_), nullptr);
        }
        if (!uv_is_closing(reinterpret_cast<uv_handle_t*>(self->stop_handle_))) {
            uv_close(reinterpret_cast<uv_handle_t*>(self->stop_handle_), nullptr);
        }
        uv_stop(self->loop_);
    });

    js_rt_ = JS_NewRuntime();
    js_ctx_ = JS_NewContext(js_rt_);
    JS_SetContextOpaque(js_ctx_, &engine_);

    JSValue global = JS_GetGlobalObject(js_ctx_);
    JS_SetPropertyStr(js_ctx_, global, "__triadSendToPhp",
                      JS_NewCFunction(js_ctx_, js_send_to_php, "__triadSendToPhp", 1));
    JS_SetPropertyStr(js_ctx_, global, "__triadSendToUi",
                      JS_NewCFunction(js_ctx_, js_send_to_ui, "__triadSendToUi", 1));
    JS_FreeValue(js_ctx_, global);

    JSValue eval_res = JS_Eval(js_ctx_, kDefaultRouterJs, std::strlen(kDefaultRouterJs),
                               "<triad-default-router>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(eval_res)) {
        JSValue ex = JS_GetException(js_ctx_);
        const char* str = JS_ToCString(js_ctx_, ex);
        std::fprintf(stderr, "[triad-runtime] Failed to load default router: %s\n", str ? str : "(unknown)");
        if (str) JS_FreeCString(js_ctx_, str);
        JS_FreeValue(js_ctx_, ex);
    }
    JS_FreeValue(js_ctx_, eval_res);
    drain_jobs();

    // Process any messages queued before thread finished init.
    drain_inbox();

    if (!stop_requested_.load()) {
        uv_run(loop_, UV_RUN_DEFAULT);
    }

    // Ensure all handles are closed cleanly before loop destruction.
    uv_run(loop_, UV_RUN_NOWAIT);
    uv_loop_close(loop_);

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

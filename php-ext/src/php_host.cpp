#include "triad/php_host.hpp"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <php_embed.h>
#include <zend_exceptions.h>
#include <zend_smart_str.h>
BEGIN_EXTERN_C()
#include <ext/json/php_json.h>
END_EXTERN_C()

namespace triad {
static PhpHost* g_php_host = nullptr;
static zend_class_entry* g_webview_ce = nullptr;
static std::string g_title;
static std::map<std::string, zval> g_bindings;
static std::map<std::string, zval> g_event_handlers;
static zval g_request_handler = {};
static bool g_has_request_handler = false;

static void clear_callbacks() {
    for (auto& [_, cb] : g_bindings) {
        zval_ptr_dtor(&cb);
    }
    g_bindings.clear();
    for (auto& [_, cb] : g_event_handlers) {
        zval_ptr_dtor(&cb);
    }
    g_event_handlers.clear();
    if (g_has_request_handler) {
        zval_ptr_dtor(&g_request_handler);
        g_has_request_handler = false;
    }
}

static std::string zval_to_json_string(zval* val) {
    smart_str buf = {0};
    php_json_encode(&buf, val, 0);
    smart_str_0(&buf);
    std::string out = buf.s ? std::string(ZSTR_VAL(buf.s), ZSTR_LEN(buf.s)) : "null";
    smart_str_free(&buf);
    return out;
}

static void json_string_to_zval(const std::string& raw, zval* out) {
    ZVAL_NULL(out);
    if (php_json_decode(out, const_cast<char*>(raw.c_str()), static_cast<int>(raw.size()), true, PHP_JSON_PARSER_DEFAULT_DEPTH) == FAILURE) {
        ZVAL_NULL(out);
    }
}

static void dispatch_php_request(const Message& msg) {
    if (!g_php_host) return;

    Message reply;
    reply.id = msg.id;
    reply.from = Endpoint::Php;
    reply.to = Endpoint::Runtime;
    reply.kind = MessageKind::Response;
    reply.method = msg.method;

    auto it = g_bindings.find(msg.method);
    zval* target_cb = nullptr;
    if (msg.method == "__request" && g_has_request_handler) {
        target_cb = &g_request_handler;
    } else if (it != g_bindings.end()) {
        target_cb = &it->second;
    }
    if (!target_cb) {
        reply.payload = nullptr;
        reply.error = json{{"code", "UNBOUND_HANDLER"}, {"message", "No PHP handler bound for " + msg.method}};
        g_php_host->engine().post_to_runtime(std::move(reply));
        return;
    }

    zval arg;
    json_string_to_zval(msg.payload.dump(), &arg);

    zval retval;
    ZVAL_UNDEF(&retval);

    zend_try {
        int call_res = call_user_function(CG(function_table), nullptr, target_cb, &retval, 1, &arg);
        if (call_res == FAILURE || EG(exception)) {
            std::string err_code = "PHP_ERROR";
            std::string err_msg = "PHP handler threw an exception";
            if (EG(exception)) {
                if (zend_is_unwind_exit(EG(exception)) || zend_is_graceful_exit(EG(exception))) {
                    err_code = "PHP_BAILOUT";
                    err_msg = "PHP fatal error or exit() caught";
                } else {
                    zval ex_msg;
                    ZVAL_UNDEF(&ex_msg);
                    zval* m = zend_read_property(zend_ce_throwable, EG(exception), "message", sizeof("message") - 1, true, &ex_msg);
                    if (m && Z_TYPE_P(m) == IS_STRING) {
                        err_msg.assign(Z_STRVAL_P(m), Z_STRLEN_P(m));
                    }
                }
                zend_clear_exception();
            }
            reply.payload = nullptr;
            reply.error = json{{"code", err_code}, {"message", err_msg}};
        } else {
            std::string encoded = zval_to_json_string(&retval);
            reply.payload = json::parse(encoded, nullptr, false);
            if (reply.payload.is_discarded()) {
                reply.payload = nullptr;
            }
            reply.error = nullptr;
        }
    } zend_catch {
        reply.payload = nullptr;
        reply.error = json{{"code", "PHP_BAILOUT"}, {"message", "PHP fatal error or exit() caught"}};
    } zend_end_try();

    zval_ptr_dtor(&arg);
    if (!Z_ISUNDEF(retval)) {
        zval_ptr_dtor(&retval);
    }

    g_php_host->engine().post_to_runtime(std::move(reply));
}

static void triad_php_log(const char* message, int /*type*/) {
    std::fprintf(stderr, "[triad-php] %s\n", message ? message : "(null)");
    std::fflush(stderr);
}
} // namespace triad

using triad::Endpoint;
using triad::Message;
using triad::MessageKind;
using triad::SizeHint;
using triad::dispatch_php_request;
using triad::g_bindings;
using triad::g_event_handlers;
using triad::g_has_request_handler;
using triad::g_php_host;
using triad::g_request_handler;
using triad::g_title;
using triad::json;
using triad::zval_to_json_string;

#include "../webview_arginfo.h"

static PHP_MINIT_FUNCTION(triad) {
    std::fprintf(stderr, "[triad-php] MINIT: register_class_WebView\n"); std::fflush(stderr);
    triad::g_webview_ce = register_class_WebView();
    return SUCCESS;
}

static zend_module_entry triad_module_entry = {
    STANDARD_MODULE_HEADER,
    "triad",
    nullptr,
    PHP_MINIT(triad),
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    "0.1.0",
    STANDARD_MODULE_PROPERTIES
};

PHP_METHOD(WebView, __construct) {
    char* title = const_cast<char*>("");
    size_t title_len = 0;
    zend_long width = 1024;
    zend_long height = 768;
    bool debug = false;

    ZEND_PARSE_PARAMETERS_START(0, 4)
        Z_PARAM_OPTIONAL
        Z_PARAM_STRING(title, title_len)
        Z_PARAM_LONG(width)
        Z_PARAM_LONG(height)
        Z_PARAM_BOOL(debug)
    ZEND_PARSE_PARAMETERS_END();

    (void)debug;
    g_title.assign(title, title_len);
    if (g_php_host) {
        std::string t = g_title;
        g_php_host->view().dispatch([t, width, height]() {
            if (!g_php_host) return;
            g_php_host->view().set_title(t);
            g_php_host->view().set_size(static_cast<int>(width), static_cast<int>(height), SizeHint::None);
        });
    }
}

PHP_METHOD(WebView, setTitle) {
    zend_string* title = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_STR(title)
    ZEND_PARSE_PARAMETERS_END();

    g_title.assign(ZSTR_VAL(title), ZSTR_LEN(title));
    if (g_php_host) {
        std::string t = g_title;
        g_php_host->view().dispatch([t]() {
            if (g_php_host) g_php_host->view().set_title(t);
        });
    }
    RETURN_ZVAL(ZEND_THIS, 1, 0);
}

PHP_METHOD(WebView, getTitle) {
    ZEND_PARSE_PARAMETERS_NONE();
    RETURN_STRINGL(g_title.c_str(), g_title.size());
}

PHP_METHOD(WebView, setSize) {
    zend_long width = 1024, height = 768, hint = 0;
    ZEND_PARSE_PARAMETERS_START(2, 3)
        Z_PARAM_LONG(width)
        Z_PARAM_LONG(height)
        Z_PARAM_OPTIONAL
        Z_PARAM_LONG(hint)
    ZEND_PARSE_PARAMETERS_END();

    if (g_php_host) {
        g_php_host->view().dispatch([width, height, hint]() {
            if (g_php_host) {
                g_php_host->view().set_size(static_cast<int>(width), static_cast<int>(height), static_cast<SizeHint>(hint));
            }
        });
    }
    RETURN_ZVAL(ZEND_THIS, 1, 0);
}

PHP_METHOD(WebView, load) {
    zend_string* asset = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_STR(asset)
    ZEND_PARSE_PARAMETERS_END();

    if (g_php_host) {
        std::string url = g_php_host->engine().app_origin();
        std::string rel(ZSTR_VAL(asset), ZSTR_LEN(asset));
        if (!url.empty() && url.back() != '/') url.push_back('/');
        if (!rel.empty() && rel.front() == '/') rel.erase(rel.begin());
        url += rel;
        g_php_host->view().dispatch([url]() {
            if (g_php_host) g_php_host->view().navigate(url);
        });
    }
    RETURN_ZVAL(ZEND_THIS, 1, 0);
}

PHP_METHOD(WebView, navigate) {
    zend_string* url = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_STR(url)
    ZEND_PARSE_PARAMETERS_END();

    if (g_php_host) {
        std::string u(ZSTR_VAL(url), ZSTR_LEN(url));
        g_php_host->view().dispatch([u]() {
            if (g_php_host) g_php_host->view().navigate(u);
        });
    }
    RETURN_ZVAL(ZEND_THIS, 1, 0);
}

PHP_METHOD(WebView, setHtml) {
    zend_string* html = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_STR(html)
    ZEND_PARSE_PARAMETERS_END();

    if (g_php_host) {
        std::string h(ZSTR_VAL(html), ZSTR_LEN(html));
        g_php_host->view().dispatch([h]() {
            if (g_php_host) g_php_host->view().set_html(h);
        });
    }
    RETURN_ZVAL(ZEND_THIS, 1, 0);
}

PHP_METHOD(WebView, eval) {
    zend_string* js = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_STR(js)
    ZEND_PARSE_PARAMETERS_END();

    if (g_php_host) {
        std::string code(ZSTR_VAL(js), ZSTR_LEN(js));
        g_php_host->view().dispatch([code]() {
            if (g_php_host) g_php_host->view().eval(code);
        });
    }
}

PHP_METHOD(WebView, bind) {
    zend_string* name = nullptr;
    zval* handler = nullptr;
    ZEND_PARSE_PARAMETERS_START(2, 2)
        Z_PARAM_STR(name)
        Z_PARAM_ZVAL(handler)
    ZEND_PARSE_PARAMETERS_END();

    if (!zend_is_callable(handler, 0, nullptr)) {
        zend_argument_type_error(2, "must be a valid callback");
        RETURN_THROWS();
    }

    std::string key(ZSTR_VAL(name), ZSTR_LEN(name));
    auto it = g_bindings.find(key);
    if (it != g_bindings.end()) {
        zval_ptr_dtor(&it->second);
    }
    zval copy;
    ZVAL_COPY(&copy, handler);
    g_bindings[key] = copy;

    RETURN_ZVAL(ZEND_THIS, 1, 0);
}

PHP_METHOD(WebView, unbind) {
    zend_string* name = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_STR(name)
    ZEND_PARSE_PARAMETERS_END();

    std::string key(ZSTR_VAL(name), ZSTR_LEN(name));
    auto it = g_bindings.find(key);
    if (it != g_bindings.end()) {
        zval_ptr_dtor(&it->second);
        g_bindings.erase(it);
    }
}

PHP_METHOD(WebView, onRequest) {
    zval* handler = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_ZVAL(handler)
    ZEND_PARSE_PARAMETERS_END();

    if (!zend_is_callable(handler, 0, nullptr)) {
        zend_argument_type_error(1, "must be a valid callback");
        RETURN_THROWS();
    }

    if (g_has_request_handler) {
        zval_ptr_dtor(&g_request_handler);
    }
    ZVAL_COPY(&g_request_handler, handler);
    g_has_request_handler = true;

    RETURN_ZVAL(ZEND_THIS, 1, 0);
}

PHP_METHOD(WebView, on) {
    zend_string* event = nullptr;
    zval* handler = nullptr;
    ZEND_PARSE_PARAMETERS_START(2, 2)
        Z_PARAM_STR(event)
        Z_PARAM_ZVAL(handler)
    ZEND_PARSE_PARAMETERS_END();

    std::string key(ZSTR_VAL(event), ZSTR_LEN(event));
    auto it = g_event_handlers.find(key);
    if (it != g_event_handlers.end()) {
        zval_ptr_dtor(&it->second);
    }
    zval copy;
    ZVAL_COPY(&copy, handler);
    g_event_handlers[key] = copy;

    RETURN_ZVAL(ZEND_THIS, 1, 0);
}

PHP_METHOD(WebView, emit) {
    zend_string* event = nullptr;
    zval* data = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 2)
        Z_PARAM_STR(event)
        Z_PARAM_OPTIONAL
        Z_PARAM_ZVAL(data)
    ZEND_PARSE_PARAMETERS_END();

    if (g_php_host) {
        Message msg;
        msg.id = "evt";
        msg.from = Endpoint::Php;
        msg.to = Endpoint::Runtime;
        msg.kind = MessageKind::Event;
        msg.method.assign(ZSTR_VAL(event), ZSTR_LEN(event));
        if (data) {
            std::string encoded = zval_to_json_string(data);
            msg.payload = json::parse(encoded, nullptr, false);
        } else {
            msg.payload = nullptr;
        }
        g_php_host->engine().post_to_runtime(std::move(msg));
    }
}

PHP_METHOD(WebView, run) {
    ZEND_PARSE_PARAMETERS_NONE();
    if (!g_php_host) return;

    while (!g_php_host->stop_requested().load()) {
        auto opt = g_php_host->inbox().wait_pop(g_php_host->stop_requested());
        if (g_php_host->stop_requested().load()) {
            break;
        }
        if (opt.has_value() && opt->kind == MessageKind::Request) {
            dispatch_php_request(*opt);
        }
    }
}

PHP_METHOD(WebView, close) {
    ZEND_PARSE_PARAMETERS_NONE();
    if (g_php_host) {
        g_php_host->stop_requested().store(true);
        g_php_host->inbox().wake_all();
        g_php_host->view().dispatch([]() {
            if (g_php_host) g_php_host->view().close();
        });
    }
}

PHP_METHOD(WebView, platform) {
    ZEND_PARSE_PARAMETERS_NONE();
#if defined(_WIN32)
    RETURN_STRING("windows");
#elif defined(__ANDROID__)
    RETURN_STRING("android");
#elif defined(__APPLE__)
    RETURN_STRING("ios");
#else
    RETURN_STRING("unknown");
#endif
}

PHP_METHOD(WebView, supports) {
    zend_string* cap = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_STR(cap)
    ZEND_PARSE_PARAMETERS_END();

    std::string c(ZSTR_VAL(cap), ZSTR_LEN(cap));
#if defined(_WIN32)
    RETURN_BOOL(c == "resize" || c == "devtools");
#else
    RETURN_FALSE;
#endif
}

namespace triad {

PhpHost::PhpHost(Engine& engine, IPlatformView& view, std::string app_dir, std::string data_dir)
    : engine_(engine), view_(view), app_dir_(std::move(app_dir)), data_dir_(std::move(data_dir)) {}

PhpHost::~PhpHost() {
    stop();
}

void PhpHost::start() {
    if (running_.exchange(true)) return;
    stop_requested_.store(false);
    g_php_host = this;
    thread_ = std::thread(&PhpHost::thread_main, this);
}

void PhpHost::stop() {
    if (!running_.load()) return;
    stop_requested_.store(true);
    inbox_.wake_all();
    if (thread_.joinable()) {
        thread_.join();
    }
    g_php_host = nullptr;
    running_.store(false);
}

void PhpHost::enqueue(Message msg) {
    if (stop_requested_.load()) return;
    inbox_.push(std::move(msg));
}

void PhpHost::thread_main() {
    std::string main_php = app_dir_ + "/main.php";

#if defined(_WIN32)
    std::string sep = ";";
#else
    std::string sep = ":";
#endif
    std::string ini =
        "html_errors=0\n"
        "implicit_flush=1\n"
        "output_buffering=0\n"
        "max_execution_time=0\n"
        "max_input_time=-1\n"
        "opcache.enable=0\n"
        "disable_functions=exec,shell_exec,system,passthru,proc_open,popen,dl\n"
        "open_basedir=\"" + app_dir_ + sep + data_dir_ + "\"\n";
#if defined(_WIN32)
    if (const char* ext_dir = std::getenv("TRIAD_PHP_EXT_DIR")) {
        ini += std::string("extension_dir=") + ext_dir + "\n";
        ini += "extension=sqlite3\n";
        ini += "extension=pdo_sqlite\n";
    }
#endif

    std::fprintf(stderr, "[triad-php] 1: sapi_startup\n"); std::fflush(stderr);
    sapi_startup(&php_embed_module);
    php_embed_module.log_message = triad_php_log;
    php_embed_module.ini_entries = ini.c_str();

    std::fprintf(stderr, "[triad-php] 2: php_module_startup (with triad MINIT)\n"); std::fflush(stderr);
    if (php_module_startup(&php_embed_module, &triad_module_entry) == FAILURE) {
        std::fprintf(stderr, "[triad-php] php_module_startup failed\n");
        sapi_shutdown();
        return;
    }

    SG(options) |= SAPI_OPTION_NO_CHDIR;
    std::fprintf(stderr, "[triad-php] 4: php_request_startup\n"); std::fflush(stderr);
    if (php_request_startup() == FAILURE) {
        std::fprintf(stderr, "[triad-php] php_request_startup failed\n");
        php_module_shutdown();
        sapi_shutdown();
        return;
    }
    SG(headers_sent) = 1;
    SG(request_info).no_headers = 1;

    std::fprintf(stderr, "[triad-php] 5: executing %s\n", main_php.c_str()); std::fflush(stderr);
    zend_file_handle file_handle;
    zend_stream_init_filename(&file_handle, main_php.c_str());

    bool bailed_out = false;
    int bailout_status = 0;
    zend_first_try {
        php_execute_script(&file_handle);
    } zend_catch {
        bailed_out = true;
        bailout_status = EG(exit_status);
        std::fprintf(stderr, "[triad-php] Caught bailout (exit_status=%d)\n", bailout_status);
        std::fflush(stderr);
    } zend_end_try();

    if (bailed_out && !stop_requested_.load()) {
        std::string err_html =
            "<!doctype html><html><body style='font-family:system-ui;padding:2rem;background:#1e1b24;color:#f8fafc'>"
            "<h1>Application Error</h1>"
            "<p>The PHP runtime exited unexpectedly (exit_status=" + std::to_string(bailout_status) + ").</p>"
            "</body></html>";
        view_.dispatch([this, err_html]() {
            view_.set_html(err_html);
        });
    }

    clear_callbacks();
    php_request_shutdown(nullptr);
    php_module_shutdown();
    sapi_shutdown();

    std::fprintf(stderr, "[triad-php] Thread exited cleanly.\n"); std::fflush(stderr);
}

} // namespace triad

#include <jni.h>
#include <android/log.h>
#include <php_embed.h>
#include <dlfcn.h>
#include <unwind.h>
#include <cstdlib>
#include <string>

#define LOG_TAG "TriadFeasibility"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

static _Unwind_Reason_Code trace_cb(struct _Unwind_Context* ctx, void* arg) {
    int* depth = static_cast<int*>(arg);
    uintptr_t pc = _Unwind_GetIP(ctx);
    Dl_info info{};
    if (dladdr(reinterpret_cast<void*>(pc), &info) && info.dli_sname) {
        LOGE("  #%d %s + 0x%zx (%s)", *depth, info.dli_sname,
             pc - reinterpret_cast<uintptr_t>(info.dli_saddr),
             info.dli_fname ? info.dli_fname : "?");
    } else if (info.dli_fname) {
        LOGE("  #%d 0x%zx (%s)", *depth,
             pc - reinterpret_cast<uintptr_t>(info.dli_fbase),
             info.dli_fname);
    }
    return (++(*depth) >= 16) ? _URC_END_OF_STACK : _URC_NO_REASON;
}

static void triad_atexit_hook() {
    LOGE("!!! ATEXIT WAS CALLED — backtrace:");
    int depth = 0;
    _Unwind_Backtrace(trace_cb, &depth);
}

static std::string g_output;

static size_t triad_ub_write(const char* str, size_t str_length) {
    g_output.append(str, str_length);
    return str_length;
}

static void triad_log_message(const char* message, int /* syslog_type_int */) {
    LOGE("PHP log: %s", message ? message : "(null)");
}

extern "C" JNIEXPORT jstring JNICALL
Java_dev_triad_feasibility_MainActivity_runPhpVersionProbe(JNIEnv* env, jobject /* thiz */) {
    static bool registered = false;
    if (!registered) {
        std::atexit(triad_atexit_hook);
        registered = true;
    }
    g_output.clear();
    LOGI("step 1: calling sapi_startup");
    sapi_startup(&php_embed_module);
    LOGI("step 2: sapi_startup OK, setting callbacks");
    php_embed_module.ub_write = triad_ub_write;
    php_embed_module.log_message = triad_log_message;
    php_embed_module.ini_entries =
        "html_errors=0\n"
        "implicit_flush=1\n"
        "output_buffering=0\n"
        "max_execution_time=0\n"
        "max_input_time=-1\n"
        "opcache.enable=0\n\0";

    LOGI("step 3: calling php_module_startup");
    if (php_module_startup(&php_embed_module, nullptr) == FAILURE) {
        LOGE("php_module_startup FAILED");
        sapi_shutdown();
        return env->NewStringUTF("ERROR: php_module_startup failed");
    }
    LOGI("step 4: php_module_startup OK, calling php_request_startup");

    SG(options) |= SAPI_OPTION_NO_CHDIR;
    if (php_request_startup() == FAILURE) {
        LOGE("php_request_startup FAILED");
        php_module_shutdown();
        sapi_shutdown();
        return env->NewStringUTF("ERROR: php_request_startup failed");
    }
    SG(headers_sent) = 1;
    SG(request_info).no_headers = 1;

    LOGI("step 5: php_request_startup OK, calling zend_eval_string");
    std::string result;
    zend_first_try {
        const char* code = "echo 'Triad Android JNI OK: PHP ' . PHP_VERSION . ' (' . PHP_SAPI . ', ' . (PHP_ZTS ? 'ZTS' : 'NTS') . ')';";
        if (zend_eval_string(code, nullptr, "triad_android_jni") == FAILURE) {
            result = "ERROR: zend_eval_string failed";
            LOGE("%s", result.c_str());
        } else {
            result = g_output;
            LOGI("step 6: %s", result.c_str());
        }
    } zend_catch {
        result = "ERROR: bailout exit_status=" + std::to_string(EG(exit_status));
        LOGE("%s", result.c_str());
    } zend_end_try();

    php_request_shutdown(nullptr);
    php_module_shutdown();
    sapi_shutdown();
    LOGI("step 7: shutdown OK");
    return env->NewStringUTF(result.c_str());
}

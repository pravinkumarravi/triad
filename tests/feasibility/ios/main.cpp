#include <cstdio>
#include <php_embed.h>

int main(int argc, char** argv) {
    sapi_startup(&php_embed_module);
    php_embed_module.ini_entries =
        "html_errors=0\n"
        "implicit_flush=1\n"
        "output_buffering=0\n"
        "max_execution_time=0\n"
        "max_input_time=-1\n"
        "opcache.enable=0\n\0";

    if (php_module_startup(&php_embed_module, nullptr) == FAILURE) {
        std::fprintf(stderr, "ERROR: php_module_startup failed\n");
        sapi_shutdown();
        return 1;
    }

    SG(options) |= SAPI_OPTION_NO_CHDIR;
    if (php_request_startup() == FAILURE) {
        std::fprintf(stderr, "ERROR: php_request_startup failed\n");
        php_module_shutdown();
        sapi_shutdown();
        return 2;
    }
    SG(headers_sent) = 1;
    SG(request_info).no_headers = 1;

    int exit_code = 0;
    zend_first_try {
        const char* code = "echo 'Triad iOS libphp feasibility OK: PHP ' . PHP_VERSION . ' (' . PHP_SAPI . ', ' . (PHP_ZTS ? 'ZTS' : 'NTS') . \")\\n\";";
        if (zend_eval_string(code, nullptr, "triad_ios_feasibility") == FAILURE) {
            std::fprintf(stderr, "ERROR: zend_eval_string failed\n");
            exit_code = 3;
        }
    } zend_catch {
        exit_code = EG(exit_status);
    } zend_end_try();

    php_request_shutdown(nullptr);
    php_module_shutdown();
    sapi_shutdown();
    return exit_code;
}

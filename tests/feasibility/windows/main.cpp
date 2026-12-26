#include <cstdio>
#ifdef _WIN32
#include <intsafe.h>
#endif
#include <php_embed.h>

int main(int argc, char** argv) {
    int exit_code = 0;

    if (php_embed_init(argc, argv) == FAILURE) {
        std::fprintf(stderr, "php_embed_init failed\n");
        return 1;
    }

    zend_first_try {
        const char* script = "echo 'Triad Windows libphp feasibility OK: PHP ' . PHP_VERSION . ' (' . PHP_SAPI . ', ' . (PHP_ZTS ? 'ZTS' : 'NTS') . \")\\n\";";
        if (zend_eval_string(script, nullptr, "triad_feasibility") == FAILURE) {
            std::fprintf(stderr, "zend_eval_string failed\n");
            exit_code = 2;
        }
    } zend_catch {
        exit_code = EG(exit_status);
    } zend_end_try();

    php_embed_shutdown();
    return exit_code;
}

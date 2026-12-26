cmake_minimum_required(VERSION 3.25)
project(triad_feasibility_windows LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(PHP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../.cache/php-win" CACHE PATH "Path to unpacked PHP Windows runtime + devel pack")
set(PHP_RUNTIME_DIR "${PHP_ROOT}/runtime")
set(PHP_DEVEL_DIR "${PHP_ROOT}/devel/php-8.5.14-devel-vs17-x64")

if(NOT EXISTS "${PHP_DEVEL_DIR}/include/sapi/embed/php_embed.h")
    message(FATAL_ERROR "php_embed.h not found under ${PHP_DEVEL_DIR}")
endif()

add_executable(php_version_host main.cpp)

target_include_directories(php_version_host PRIVATE
    "${PHP_DEVEL_DIR}/include"
    "${PHP_DEVEL_DIR}/include/main"
    "${PHP_DEVEL_DIR}/include/Zend"
    "${PHP_DEVEL_DIR}/include/TSRM"
    "${PHP_DEVEL_DIR}/include/ext"
    "${PHP_DEVEL_DIR}/include/win32"
    "${PHP_DEVEL_DIR}/include/sapi/embed"
)

target_compile_definitions(php_version_host PRIVATE
    ZEND_WIN32=1
    PHP_WIN32=1
    ENABLE_INTSAFE_SIGNED_FUNCTIONS=1
    HAVE_SOCKADDR_UN=1
    WIN32
    _WINDOWS
    _MBCS
    ZEND_DEBUG=0
)

target_link_libraries(php_version_host PRIVATE
    "${PHP_RUNTIME_DIR}/php8embed.lib"
    "${PHP_DEVEL_DIR}/lib/php8.lib"
    ws2_32
)

add_custom_command(TARGET php_version_host POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${PHP_RUNTIME_DIR}/php8.dll"
        "$<TARGET_FILE_DIR:php_version_host>/php8.dll"
)

cmake_minimum_required(VERSION 3.22.1)
project(triad_probe LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(PHP_PREBUILT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../../../.cache/php-android/${ANDROID_ABI}" CACHE PATH "Prebuilt Android libphp prefix")

if(NOT EXISTS "${PHP_PREBUILT_DIR}/include/php/sapi/embed/php_embed.h")
    message(FATAL_ERROR "Android libphp headers not found at ${PHP_PREBUILT_DIR}/include/php/sapi/embed/php_embed.h")
endif()

add_library(triad_probe SHARED triad_probe.cpp)

target_include_directories(triad_probe PRIVATE
    "${PHP_PREBUILT_DIR}/include/php"
    "${PHP_PREBUILT_DIR}/include/php/main"
    "${PHP_PREBUILT_DIR}/include/php/Zend"
    "${PHP_PREBUILT_DIR}/include/php/TSRM"
    "${PHP_PREBUILT_DIR}/include/php/ext"
    "${PHP_PREBUILT_DIR}/include/php/sapi/embed"
)

target_link_options(triad_probe PRIVATE
    "-Wl,-z,max-page-size=16384"
    "-Wl,-z,common-page-size=16384"
)

add_library(php SHARED IMPORTED)
set_target_properties(php PROPERTIES IMPORTED_LOCATION "${PHP_PREBUILT_DIR}/lib/libphp.so")

target_link_libraries(triad_probe PRIVATE
    php
    android
    log
)

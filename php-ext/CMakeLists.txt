set(PHP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.cache/php-win" CACHE PATH "Path to unpacked PHP Windows runtime + devel pack")
set(PHP_RUNTIME_DIR "${PHP_ROOT}/runtime")
set(PHP_DEVEL_DIR "${PHP_ROOT}/devel/php-8.5.14-devel-vs17-x64")

add_library(triad_php STATIC
    src/php_host.cpp
)

target_include_directories(triad_php PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

if(WIN32)
    target_include_directories(triad_php PRIVATE
        "${PHP_DEVEL_DIR}/include"
        "${PHP_DEVEL_DIR}/include/main"
        "${PHP_DEVEL_DIR}/include/Zend"
        "${PHP_DEVEL_DIR}/include/TSRM"
        "${PHP_DEVEL_DIR}/include/ext"
        "${PHP_DEVEL_DIR}/include/sapi/embed"
    )
    target_compile_definitions(triad_php PRIVATE
        ZEND_WIN32=1
        PHP_WIN32=1
        ENABLE_INTSAFE_SIGNED_FUNCTIONS=1
        HAVE_SOCKADDR_UN=1
        WIN32
        _WINDOWS
        _MBCS
        ZEND_DEBUG=0
    )
    target_link_libraries(triad_php PUBLIC
        triad_core
        "${PHP_RUNTIME_DIR}/php8embed.lib"
        "${PHP_DEVEL_DIR}/lib/php8.lib"
        ws2_32
    )
elseif(ANDROID)
    set(PHP_ANDROID_DIR "${CMAKE_SOURCE_DIR}/.cache/php-android/${ANDROID_ABI}" CACHE PATH "Prebuilt Android libphp prefix")
    target_include_directories(triad_php PRIVATE
        "${PHP_ANDROID_DIR}/include/php"
        "${PHP_ANDROID_DIR}/include/php/main"
        "${PHP_ANDROID_DIR}/include/php/Zend"
        "${PHP_ANDROID_DIR}/include/php/TSRM"
        "${PHP_ANDROID_DIR}/include/php/ext"
        "${PHP_ANDROID_DIR}/include/php/sapi/embed"
    )
    add_library(php_prebuilt SHARED IMPORTED GLOBAL)
    set_target_properties(php_prebuilt PROPERTIES IMPORTED_LOCATION "${PHP_ANDROID_DIR}/lib/libphp.so")
    target_link_libraries(triad_php PUBLIC
        triad_core
        php_prebuilt
        android
        log
    )
elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(PHP_IOS_DIR "${CMAKE_SOURCE_DIR}/build-ios/out/sim-arm64" CACHE PATH "Prebuilt iOS libphp prefix")
    target_include_directories(triad_php PRIVATE
        "${PHP_IOS_DIR}/include/php"
        "${PHP_IOS_DIR}/include/php/main"
        "${PHP_IOS_DIR}/include/php/Zend"
        "${PHP_IOS_DIR}/include/php/TSRM"
        "${PHP_IOS_DIR}/include/php/ext"
        "${PHP_IOS_DIR}/include/php/sapi/embed"
    )
    target_link_libraries(triad_php PUBLIC
        triad_core
        "${PHP_IOS_DIR}/lib/libphp.a"
        m dl resolv iconv
    )
endif()

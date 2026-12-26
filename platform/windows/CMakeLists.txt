set(PHP_ROOT "${CMAKE_SOURCE_DIR}/.cache/php-win" CACHE PATH "Path to unpacked PHP Windows runtime + devel pack")
set(PHP_RUNTIME_DIR "${PHP_ROOT}/runtime")

add_executable(triad_windows
    src/windows_view.cpp
    src/main.cpp
    "${CMAKE_SOURCE_DIR}/plugins/windows/windows_plugins.cpp"
)

target_include_directories(triad_windows PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_SOURCE_DIR}/plugins/windows"
)

target_link_libraries(triad_windows PRIVATE
    triad_core
    triad_runtime
    triad_php
    webview::core_static
    shlwapi
    shell32
    comdlg32
)

add_custom_command(TARGET triad_windows POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${PHP_RUNTIME_DIR}/php8.dll"
        "$<TARGET_FILE_DIR:triad_windows>/php8.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/js-sdk/triad.js"
        "$<TARGET_FILE_DIR:triad_windows>/triad.js"
)

add_executable(triad_phase3_test
    phase3_test.cpp
    "${CMAKE_SOURCE_DIR}/plugins/windows/windows_plugins.cpp"
)

target_include_directories(triad_phase3_test PRIVATE
    "${CMAKE_SOURCE_DIR}/plugins/windows"
)

target_link_libraries(triad_phase3_test PRIVATE
    triad_core
    triad_runtime
    triad_php
    shell32
    comdlg32
)

if(WIN32)
    add_executable(triad_plugin_ui_verify
        plugin_ui_verify.cpp
        "${CMAKE_SOURCE_DIR}/plugins/windows/windows_plugins.cpp"
    )
    target_include_directories(triad_plugin_ui_verify PRIVATE
        "${CMAKE_SOURCE_DIR}/plugins/windows"
    )
    target_link_libraries(triad_plugin_ui_verify PRIVATE
        triad_core
        triad_runtime
        shell32
        comdlg32
        user32
    )

    set(PHP_ROOT "${CMAKE_SOURCE_DIR}/.cache/php-win")
    add_custom_command(TARGET triad_phase3_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${PHP_ROOT}/runtime/php8.dll"
            "$<TARGET_FILE_DIR:triad_phase3_test>/php8.dll"
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:triad_phase3_test>/ext"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${PHP_ROOT}/runtime/ext/php_sqlite3.dll"
            "$<TARGET_FILE_DIR:triad_phase3_test>/ext/php_sqlite3.dll"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${PHP_ROOT}/runtime/ext/php_pdo_sqlite.dll"
            "$<TARGET_FILE_DIR:triad_phase3_test>/ext/php_pdo_sqlite.dll"
    )
endif()

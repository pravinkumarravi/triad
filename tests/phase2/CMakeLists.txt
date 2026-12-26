add_executable(triad_phase2_stress
    stress_test.cpp
)

target_link_libraries(triad_phase2_stress PRIVATE
    triad_core
    triad_runtime
    triad_php
)

if(WIN32)
    set(PHP_ROOT "${CMAKE_SOURCE_DIR}/.cache/php-win")
    add_custom_command(TARGET triad_phase2_stress POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${PHP_ROOT}/runtime/php8.dll"
            "$<TARGET_FILE_DIR:triad_phase2_stress>/php8.dll"
    )
endif()

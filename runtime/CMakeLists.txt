add_library(triad_runtime STATIC
    src/runtime.cpp
)

target_include_directories(triad_runtime PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(triad_runtime PUBLIC
    triad_core
    qjs
    uv_a
)

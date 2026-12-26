add_library(triad_core STATIC
    src/engine.cpp
)

target_include_directories(triad_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(triad_core PUBLIC
    nlohmann_json::nlohmann_json
)

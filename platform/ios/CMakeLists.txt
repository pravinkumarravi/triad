add_library(triad_ios STATIC
    TriadIOS/TriadBridge.mm
)

target_compile_options(triad_ios PRIVATE -fobjc-arc)

target_include_directories(triad_ios PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/TriadIOS"
)

target_link_libraries(triad_ios PUBLIC
    triad_core
    triad_runtime
    triad_php
    "-framework Foundation"
    "-framework UIKit"
    "-framework WebKit"
)

add_library(triad_ios STATIC
    TriadIOS/TriadBridge.mm
    "${CMAKE_SOURCE_DIR}/plugins/ios/ios_plugins.mm"
)

target_compile_options(triad_ios PRIVATE -fobjc-arc)

target_include_directories(triad_ios PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/TriadIOS"
    "${CMAKE_SOURCE_DIR}/plugins/ios"
)

target_link_libraries(triad_ios PUBLIC
    triad_core
    triad_runtime
    triad_php
    "-framework Foundation"
    "-framework UIKit"
    "-framework WebKit"
    "-framework UserNotifications"
    "-framework UniformTypeIdentifiers"
)

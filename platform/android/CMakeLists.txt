add_library(triad_android SHARED
    src/triad_android.cpp
)

target_link_options(triad_android PRIVATE
    "-Wl,-z,max-page-size=16384"
    "-Wl,-z,common-page-size=16384"
)

target_link_libraries(triad_android PRIVATE
    triad_core
    triad_runtime
    triad_php
    android
    log
)

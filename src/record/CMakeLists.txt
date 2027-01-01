add_library(record STATIC
    recorder.cpp
    retention.cpp
    recordings.cpp
)
target_link_libraries(record PUBLIC core PkgConfig::GST)

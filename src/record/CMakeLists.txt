add_library(record STATIC
    recorder.cpp
    retention.cpp
    recordings.cpp
    keep_days.cpp
    disk_finder.cpp
)
target_link_libraries(record PUBLIC core PkgConfig::GST)

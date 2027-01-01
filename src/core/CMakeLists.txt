# Dùng chung cho mọi phần, không dính GStreamer
add_library(core STATIC
    config_loader.cpp
    logger.cpp
    log_file.cpp
    local_time.cpp
    backoff.cpp
)
target_include_directories(core PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(core PUBLIC Threads::Threads PRIVATE PkgConfig::YAML)

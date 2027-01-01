add_library(api STATIC
    http_server.cpp
    auth.cpp
    camera_form.cpp
)
target_include_directories(api SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third-party)
target_link_libraries(api PUBLIC app core Threads::Threads PRIVATE PkgConfig::SODIUM)

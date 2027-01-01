add_library(camera STATIC
    camera_source.cpp
)
target_link_libraries(camera PUBLIC core PkgConfig::GST)

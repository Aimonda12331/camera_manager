add_library(stream STATIC
    rtsp_restreamer.cpp
)
target_link_libraries(stream PUBLIC core PkgConfig::GST PRIVATE PkgConfig::GST_RTSP)

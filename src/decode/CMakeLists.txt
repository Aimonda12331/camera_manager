add_library(decode STATIC
    decoder.cpp
    jetson_decoder.cpp
    rockchip_decoder.cpp
    raspberry_decoder.cpp
    cpu_decoder.cpp
)
target_link_libraries(decode PUBLIC core PkgConfig::GST)

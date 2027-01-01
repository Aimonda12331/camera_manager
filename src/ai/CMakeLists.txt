add_library(ai STATIC
    frame_queue.cpp
    jetson_engine.cpp
    rockchip_engine.cpp
    cpu_engine.cpp
)
target_link_libraries(ai PUBLIC decode core)

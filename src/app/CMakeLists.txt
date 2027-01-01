add_library(app STATIC
    camera_session.cpp
    camera_manager.cpp
)
target_link_libraries(app PUBLIC camera record stream core)

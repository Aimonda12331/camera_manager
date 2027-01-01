cmake_minimum_required(VERSION 3.10.2)
project(camera-manager LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
add_compile_options(-Wall -Wextra)

# Trên Jetson: sudo apt install libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
#     libgstrtspserver-1.0-dev libyaml-cpp-dev libsodium-dev
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GST REQUIRED IMPORTED_TARGET gstreamer-1.0)
pkg_check_modules(GST_RTSP REQUIRED IMPORTED_TARGET gstreamer-app-1.0 gstreamer-rtsp-1.0 gstreamer-rtsp-server-1.0)
pkg_check_modules(YAML REQUIRED IMPORTED_TARGET yaml-cpp)
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)

add_subdirectory(src/core)
add_subdirectory(src/camera)
add_subdirectory(src/decode)
add_subdirectory(src/app)
add_subdirectory(src/record)
add_subdirectory(src/stream)
add_subdirectory(src/storage)
add_subdirectory(src/api)
add_subdirectory(src/ai)

add_executable(camera_manager src/main.cpp)
target_link_libraries(camera_manager PRIVATE app api)

enable_testing()
add_subdirectory(tests)

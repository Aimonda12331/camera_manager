add_executable(test_core test_core.cpp)
target_link_libraries(test_core PRIVATE core)
add_test(NAME core COMMAND test_core ${PROJECT_SOURCE_DIR}/tests/cameras_test.yaml)


add_executable(test_recordings test_recordings.cpp)
target_link_libraries(test_recordings PRIVATE record)
add_test(NAME recordings COMMAND test_recordings)

add_executable(test_auth test_auth.cpp)
target_link_libraries(test_auth PRIVATE api)
add_test(NAME auth COMMAND test_auth)

add_executable(test_retention test_retention.cpp)
target_link_libraries(test_retention PRIVATE record)
add_test(NAME retention COMMAND test_retention)

add_executable(test_disk_finder test_disk_finder.cpp)
target_link_libraries(test_disk_finder PRIVATE record)
add_test(NAME disk_finder COMMAND test_disk_finder)

add_executable(test_manager test_manager.cpp)
target_link_libraries(test_manager PRIVATE app)
add_test(NAME manager COMMAND test_manager)
set_tests_properties(manager PROPERTIES TIMEOUT 120)

add_executable(test_log_file test_log_file.cpp)
target_link_libraries(test_log_file PRIVATE core)
add_test(NAME log_file COMMAND test_log_file)


add_executable(test_edit_camera test_edit_camera.cpp)
target_link_libraries(test_edit_camera PRIVATE api)
add_test(NAME edit_camera COMMAND test_edit_camera)
set_tests_properties(edit_camera PROPERTIES TIMEOUT 120)

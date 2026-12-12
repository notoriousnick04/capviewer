add_executable(test_cli test_cli.cpp)
target_link_libraries(test_cli PRIVATE capviewer_core)
target_compile_options(test_cli PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME cli COMMAND test_cli)

add_executable(test_scoring test_scoring.cpp)
target_link_libraries(test_scoring PRIVATE capviewer_core)
target_compile_options(test_scoring PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME scoring COMMAND test_scoring)

add_executable(test_v4l_util test_v4l_util.cpp)
target_link_libraries(test_v4l_util PRIVATE capviewer_core)
target_compile_options(test_v4l_util PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME v4l_util COMMAND test_v4l_util)

add_executable(test_device test_device.cpp)
target_link_libraries(test_device PRIVATE capviewer_core)
target_compile_options(test_device PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME device COMMAND test_device)

add_executable(test_stats test_stats.cpp)
target_link_libraries(test_stats PRIVATE capviewer_core)
target_compile_options(test_stats PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME stats COMMAND test_stats)

add_executable(test_hotplug test_hotplug.cpp)
target_link_libraries(test_hotplug PRIVATE capviewer_core)
target_compile_options(test_hotplug PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME hotplug COMMAND test_hotplug)

add_executable(test_stream_health test_stream_health.cpp)
target_link_libraries(test_stream_health PRIVATE capviewer_core)
target_compile_options(test_stream_health PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME stream_health COMMAND test_stream_health)

add_executable(test_retry_countdown test_retry_countdown.cpp)
target_link_libraries(test_retry_countdown PRIVATE capviewer_core)
target_compile_options(test_retry_countdown PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME retry_countdown COMMAND test_retry_countdown)

add_executable(test_stream_recovery test_stream_recovery.cpp)
target_link_libraries(test_stream_recovery PRIVATE capviewer_core)
target_compile_options(test_stream_recovery PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME stream_recovery COMMAND test_stream_recovery)

add_executable(test_config test_config.cpp)
target_link_libraries(test_config PRIVATE capviewer_core)
target_compile_options(test_config PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME config COMMAND test_config)

add_executable(test_ui_state test_ui_state.cpp)
target_link_libraries(test_ui_state PRIVATE capviewer_core)
target_compile_options(test_ui_state PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME ui_state COMMAND test_ui_state)

add_executable(test_audio_ring test_audio_ring.cpp)
target_link_libraries(test_audio_ring PRIVATE capviewer_core Threads::Threads)
target_compile_options(test_audio_ring PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME audio_ring COMMAND test_audio_ring)

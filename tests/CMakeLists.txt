# The tests are an exporting executable, like vsh, so they load a real plugin.
add_executable(vsh_tests tests.cpp ../src/custom_render_plugin/icon_settings.cpp)
target_link_libraries(vsh_tests PRIVATE vsh_core)
set_target_properties(vsh_tests PROPERTIES ENABLE_EXPORTS ON)
openvsh_warnings(vsh_tests)

add_library(test_plugin MODULE test_plugin.cpp)
target_include_directories(test_plugin PRIVATE ../src)
target_link_libraries(test_plugin PRIVATE vsh_tests)
set_target_properties(test_plugin PROPERTIES PREFIX ""
    LIBRARY_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:vsh_tests>/dev_flash/vsh/module")
openvsh_warnings(test_plugin)

# Independent, so `ctest -j` runs them together.
add_test(NAME unit COMMAND vsh_tests)
if(OPENVSH_FIRMWARE_DIR)
    add_test(NAME firmware COMMAND vsh_tests "${OPENVSH_FIRMWARE_DIR}")
else()
    message(STATUS "OPENVSH_FIRMWARE_DIR is not set, so the firmware tests are off")
endif()

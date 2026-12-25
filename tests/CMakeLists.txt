# The tests are an exporting executable, like vsh, so they load a real plugin.
add_executable(vsh_tests tests.cpp
    ../src/category_setting_plugin/setting_list.cpp
    ../src/custom_render_plugin/icon_settings.cpp
    ../src/custom_render_plugin/mnu.cpp
    ../src/custom_render_plugin/particles.cpp
    ../src/custom_render_plugin/scene.cpp
    ../src/custom_render_plugin/scene_settings.cpp
    ../src/custom_render_plugin/scene_tables.cpp
    ../src/custom_render_plugin/system_colour.cpp
    ../src/custom_render_plugin/wave.cpp
    ../src/explore_plugin/category.cpp
    ../src/oskfullkeypanel_plugin/key_map.cpp
    ../src/paf_ext/ac3.cpp
    ../src/raf/player.cpp
    ../src/raf/scene.cpp
    ../src/sysconf_plugin/setting_page.cpp
    ../src/sysconf_plugin/sound_config.cpp
    ../src/sysconf_plugin/theme_config.cpp
    ../src/xmbml/xmbml.cpp)
target_link_libraries(vsh_tests PRIVATE vsh_core)
target_include_directories(vsh_tests PRIVATE ${zlib_SOURCE_DIR} ${zlib_BINARY_DIR})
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
# Reads the firmware that vsh has installed beside itself, and is skipped without it.
add_test(NAME firmware COMMAND vsh_tests "$<TARGET_FILE_DIR:vsh>/dev_flash")
set_tests_properties(firmware PROPERTIES SKIP_RETURN_CODE 77)

cmake_minimum_required(VERSION 3.25)
project(OpenVSH VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

# PAF classes cross the executable/plugin boundary, so everything must share
# one C++ runtime.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

set(OPENVSH_FIRMWARE_DIR "" CACHE PATH
    "A 4.93 dev_flash folder. Enables the tests that read firmware files, and is what vsh uses by default.")
if(OPENVSH_FIRMWARE_DIR)
    file(GENERATE OUTPUT "$<TARGET_FILE_DIR:vsh>/firmware.txt" CONTENT "${OPENVSH_FIRMWARE_DIR}\n")
endif()

include(FetchContent)
set(FETCHCONTENT_QUIET ON)
set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(zlib
    GIT_REPOSITORY https://github.com/madler/zlib.git
    GIT_TAG v1.3.1 GIT_SHALLOW ON EXCLUDE_FROM_ALL)
FetchContent_Declare(vulkan_headers
    GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
    GIT_TAG v1.3.290 GIT_SHALLOW ON EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(zlib vulkan_headers)
FetchContent_Declare(volk
    GIT_REPOSITORY https://github.com/zeux/volk.git
    GIT_TAG 1.3.295 GIT_SHALLOW ON EXCLUDE_FROM_ALL)
# Only its command-line compiler is used, at build time.
set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glslang
    GIT_REPOSITORY https://github.com/KhronosGroup/glslang.git
    GIT_TAG 14.3.0 GIT_SHALLOW ON EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(glslang)
# The console's cellFont also draws with FreeType.
foreach(library ZLIB BZIP2 PNG HARFBUZZ BROTLI)
    set(FT_DISABLE_${library} ON CACHE BOOL "" FORCE)
endforeach()
FetchContent_Declare(freetype
    GIT_REPOSITORY https://github.com/freetype/freetype.git
    GIT_TAG VER-2-13-3 GIT_SHALLOW ON EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(freetype)
set(VOLK_PULL_IN_VULKAN OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(volk)
target_link_libraries(volk PUBLIC Vulkan::Headers)

function(openvsh_warnings target)
    if(MSVC)
        # C4251: exported classes hold standard library members. Safe while
        # every binary shares one compiler and runtime, which we require.
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /wd4251)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
endfunction()

# Shared by vsh and the tests. Plugins never link this; they import from vsh.
add_library(vsh_core OBJECT
    src/cxml/qrc.cpp
    src/np/service.cpp
    src/paf/controls.cpp
    src/paf/custom_render.cpp
    src/paf/font.cpp
    src/paf/gim.cpp
    src/paf/job.cpp
    src/paf/key_repeat.cpp
    src/paf/layout_table.cpp
    src/paf/log.cpp
    src/paf/menu_list.cpp
    src/paf/module.cpp
    src/paf/pad.cpp
    src/paf/png.cpp
    src/paf/rco.cpp
    src/paf/sound.cpp
    src/paf/text.cpp
    src/paf/timer.cpp
    src/paf/unicode.cpp
    src/paf/view.cpp
    src/paf/widget.cpp
    src/paf/xm_bar.cpp
    src/paf/xm_list.cpp
    src/platform/local_time.cpp
    src/platform/path_resolver.cpp
    src/pup/pup.cpp
    src/vsh/date_time.cpp
    src/vsh/firmware.cpp
    src/vsh/message_dialog.cpp
    src/vsh/keyboard.cpp
    src/vsh/option_menu.cpp
    src/vsh/startup.cpp
    src/xmw/registry.cpp
    src/xsetting/settings.cpp
    src/xuser/users.cpp)
target_include_directories(vsh_core PUBLIC src)
target_compile_definitions(vsh_core PUBLIC PAF_BUILD)
target_link_libraries(vsh_core PUBLIC zlibstatic freetype)
target_include_directories(vsh_core PRIVATE ${zlib_SOURCE_DIR} ${zlib_BINARY_DIR})
if(WIN32)
    target_sources(vsh_core PRIVATE src/platform/win32/crypto.cpp
        src/platform/win32/library.cpp)
    target_link_libraries(vsh_core PUBLIC bcrypt)
else()
    message(FATAL_ERROR "Only the Windows platform layer exists so far.")
endif()
openvsh_warnings(vsh_core)

# Compiles icon.frag to icon_frag.h, which holds the SPIR-V as `icon_frag`.
function(openvsh_add_shaders target)
    set(out ${CMAKE_CURRENT_BINARY_DIR}/shaders/${target})
    foreach(source ${ARGN})
        get_filename_component(name ${source} NAME)
        get_filename_component(folder ${source} DIRECTORY)
        file(GLOB includes CONFIGURE_DEPENDS ${folder}/*.glsl)
        string(REPLACE "." "_" name ${name})
        add_custom_command(OUTPUT ${out}/${name}.h
            COMMAND ${CMAKE_COMMAND} -E make_directory ${out}
            COMMAND glslang-standalone --quiet --target-env vulkan1.3
                --vn ${name} -o ${out}/${name}.h ${CMAKE_CURRENT_SOURCE_DIR}/${source}
            DEPENDS glslang-standalone ${source} ${includes}
            VERBATIM)
        target_sources(${target} PRIVATE ${out}/${name}.h)
    endforeach()
    target_include_directories(${target} PRIVATE ${out})
endfunction()

add_executable(vsh
    src/vsh/main.cpp
    src/gfx/renderer.cpp
    src/platform/win32/audio.cpp
    src/platform/win32/console.cpp
    src/platform/win32/gamepad.cpp
    src/platform/win32/setup.cpp
    src/platform/win32/window.cpp)
target_link_libraries(vsh PRIVATE vsh_core volk avrt comctl32 comdlg32 hid ole32 shell32 xinput)
target_include_directories(vsh INTERFACE src)
target_compile_definitions(vsh PRIVATE UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_definitions(volk PUBLIC VK_USE_PLATFORM_WIN32_KHR)
set_target_properties(vsh PROPERTIES ENABLE_EXPORTS ON)
# Only Debug builds open a console. The others log to vsh.log and keep using main().
set_target_properties(vsh PROPERTIES WIN32_EXECUTABLE "$<NOT:$<CONFIG:Debug>>")
if(MSVC)
    target_link_options(vsh PRIVATE "$<$<NOT:$<CONFIG:Debug>>:/ENTRY:mainCRTStartup>")
endif()
openvsh_warnings(vsh)
openvsh_add_shaders(vsh src/gfx/shaders/sprite.vert src/gfx/shaders/sprite.frag)

# One library per firmware .sprx, stored at the same path as on the console.
function(openvsh_add_sprx name)
    add_library(${name} MODULE ${ARGN})
    target_link_libraries(${name} PRIVATE vsh)
    set_target_properties(${name} PROPERTIES PREFIX ""
        LIBRARY_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:vsh>/dev_flash/vsh/module")
    openvsh_warnings(${name})
endfunction()

openvsh_add_sprx(basic_plugins
    src/basic_plugins/basic_plugins.cpp
    src/basic_plugins/busy.cpp
    src/basic_plugins/navi.cpp)
openvsh_add_sprx(paf_ext src/paf_ext/ac3.cpp src/paf_ext/paf_ext.cpp)
openvsh_add_sprx(raf src/raf/player.cpp src/raf/raf.cpp src/raf/scene.cpp)
openvsh_add_shaders(raf src/raf/shaders/sce01.frag src/raf/shaders/sce01.vert)
target_link_libraries(raf PRIVATE zlibstatic)
target_include_directories(raf PRIVATE ${zlib_SOURCE_DIR} ${zlib_BINARY_DIR})
openvsh_add_sprx(xmb_plugin
    src/xmb_plugin/indicator.cpp
    src/xmb_plugin/xmb_plugin.cpp)
openvsh_add_sprx(explore_plugin
    src/explore_plugin/category.cpp
    src/explore_plugin/explore_plugin.cpp
    src/explore_plugin/friend_rows.cpp
    src/explore_plugin/rows.cpp
    src/xmbml/xmbml.cpp)
openvsh_add_sprx(user_plugin src/user_plugin/user_plugin.cpp)
openvsh_add_sprx(osk_plugin src/osk_plugin/osk_plugin.cpp)
openvsh_add_sprx(oskfullkeypanel_plugin
    src/oskfullkeypanel_plugin/key_map.cpp
    src/oskfullkeypanel_plugin/oskfullkeypanel_plugin.cpp)
openvsh_add_sprx(npsignin_plugin src/npsignin_plugin/npsignin_plugin.cpp)
openvsh_add_sprx(category_setting_plugin
    src/category_setting_plugin/category_setting_plugin.cpp
    src/category_setting_plugin/setting_list.cpp)
openvsh_add_sprx(sysconf_plugin
    src/sysconf_plugin/setting_page.cpp
    src/sysconf_plugin/sound_config.cpp
    src/sysconf_plugin/sysconf_plugin.cpp
    src/sysconf_plugin/theme_config.cpp)
openvsh_add_sprx(custom_render_plugin
    src/custom_render_plugin/custom_render_plugin.cpp
    src/custom_render_plugin/firmware_files.cpp
    src/custom_render_plugin/icon_renderer.cpp
    src/custom_render_plugin/icon_settings.cpp
    src/custom_render_plugin/mnu.cpp
    src/custom_render_plugin/particles.cpp
    src/custom_render_plugin/scene.cpp
    src/custom_render_plugin/scene_renderer.cpp
    src/custom_render_plugin/scene_settings.cpp
    src/custom_render_plugin/scene_tables.cpp
    src/custom_render_plugin/system_colour.cpp
    src/custom_render_plugin/wave.cpp)
openvsh_add_shaders(custom_render_plugin
    src/custom_render_plugin/shaders/backdrop.frag
    src/custom_render_plugin/shaders/backdrop_music.frag
    src/custom_render_plugin/shaders/capture.frag
    src/custom_render_plugin/shaders/composite.frag
    src/custom_render_plugin/shaders/copy.frag
    src/custom_render_plugin/shaders/fullscreen.vert
    src/custom_render_plugin/shaders/gaussian.frag
    src/custom_render_plugin/shaders/glare_apply.frag
    src/custom_render_plugin/shaders/glare_level.frag
    src/custom_render_plugin/shaders/glare_source.frag
    src/custom_render_plugin/shaders/icon.frag
    src/custom_render_plugin/shaders/icon.vert
    src/custom_render_plugin/shaders/particle_glare.frag
    src/custom_render_plugin/shaders/particle_glare.vert
    src/custom_render_plugin/shaders/particle_quad.frag
    src/custom_render_plugin/shaders/particle_quad.vert
    src/custom_render_plugin/shaders/wave.frag
    src/custom_render_plugin/shaders/wave.vert)

enable_testing()
add_subdirectory(tests)

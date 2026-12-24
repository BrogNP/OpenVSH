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
    "A 4.93 dev_flash folder. Enables the tests that read firmware files.")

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
    src/paf/job.cpp
    src/paf/key_repeat.cpp
    src/paf/layout_table.cpp
    src/paf/log.cpp
    src/paf/module.cpp
    src/paf/rco.cpp
    src/paf/timer.cpp
    src/paf/view.cpp
    src/paf/widget.cpp
    src/paf/xm_bar.cpp
    src/platform/path_resolver.cpp
    src/vsh/startup.cpp)
target_include_directories(vsh_core PUBLIC src)
target_compile_definitions(vsh_core PUBLIC PAF_BUILD)
target_link_libraries(vsh_core PUBLIC zlibstatic)
target_include_directories(vsh_core PRIVATE ${zlib_SOURCE_DIR} ${zlib_BINARY_DIR})
if(WIN32)
    target_sources(vsh_core PRIVATE src/platform/win32/library.cpp)
else()
    message(FATAL_ERROR "Only the Windows platform layer exists so far.")
endif()
openvsh_warnings(vsh_core)

add_executable(vsh
    src/vsh/main.cpp
    src/gfx/renderer.cpp
    src/platform/win32/window.cpp)
target_link_libraries(vsh PRIVATE vsh_core volk xinput)
target_include_directories(vsh INTERFACE src)
target_compile_definitions(vsh PRIVATE UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_definitions(volk PUBLIC VK_USE_PLATFORM_WIN32_KHR)
set_target_properties(vsh PROPERTIES ENABLE_EXPORTS ON)
openvsh_warnings(vsh)

# One library per firmware .sprx, stored at the same path as on the console.
function(openvsh_add_sprx name)
    add_library(${name} MODULE ${ARGN})
    target_link_libraries(${name} PRIVATE vsh)
    set_target_properties(${name} PROPERTIES PREFIX ""
        LIBRARY_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:vsh>/dev_flash/vsh/module")
    openvsh_warnings(${name})
endfunction()

openvsh_add_sprx(xmb_plugin src/xmb_plugin/xmb_plugin.cpp)

enable_testing()
add_subdirectory(tests)

cmake_minimum_required(VERSION 3.20)
project(capviewer VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Core logic, unit-testable without a display or a capture device.
add_library(capviewer_core
    src/cli.cpp
    src/scoring.cpp
    src/device.cpp
    src/capture.cpp
    src/config.cpp
    src/ui_state.cpp
    src/hotplug.cpp
)
target_include_directories(capviewer_core PUBLIC src)
target_compile_definitions(capviewer_core PUBLIC CAPVIEWER_VERSION="${PROJECT_VERSION}")
target_compile_options(capviewer_core PRIVATE -Wall -Wextra -Wpedantic)

# --- GUI dependencies (vendored; no root installs) -------------------------

include(FetchContent)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_WAYLAND ON CACHE BOOL "" FORCE)
set(GLFW_BUILD_X11 OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(glfw)

# Dear ImGui: HUD only. Vendored via FetchContent (no root installs).
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.9
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(imgui)

find_library(GLESV2_LIBRARY GLESv2 REQUIRED)

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_compile_definitions(imgui PUBLIC IMGUI_IMPL_OPENGL_ES3)
target_link_libraries(imgui PUBLIC glfw ${GLESV2_LIBRARY})

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(ALSA REQUIRED alsa)
pkg_check_modules(WAYLAND_CLIENT REQUIRED wayland-client)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)

set(TEARING_XML "${WAYLAND_PROTOCOLS_DIR}/staging/tearing-control/tearing-control-v1.xml")
set(TEARING_C "${CMAKE_BINARY_DIR}/generated/tearing-control-v1-protocol.c")
set(TEARING_H "${CMAKE_BINARY_DIR}/generated/tearing-control-v1-client-protocol.h")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated")

add_custom_command(
    OUTPUT "${TEARING_C}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${TEARING_XML}" "${TEARING_C}"
    DEPENDS "${TEARING_XML}"
    VERBATIM
)
add_custom_command(
    OUTPUT "${TEARING_H}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${TEARING_XML}" "${TEARING_H}"
    DEPENDS "${TEARING_XML}"
    VERBATIM
)

add_library(capviewer_wayland "${TEARING_C}" "${TEARING_H}")
target_include_directories(capviewer_wayland PUBLIC "${CMAKE_BINARY_DIR}/generated")
target_include_directories(capviewer_wayland PUBLIC ${WAYLAND_CLIENT_INCLUDE_DIRS})
target_link_libraries(capviewer_wayland PUBLIC ${WAYLAND_CLIENT_LIBRARIES})
target_compile_options(capviewer_wayland PRIVATE -Wall -Wextra -Wpedantic)

add_executable(capviewer
    src/main.cpp
    src/viewer.cpp
    src/audio.cpp
    src/ui_render.cpp
)
target_include_directories(capviewer PRIVATE ${ALSA_INCLUDE_DIRS})
target_link_libraries(capviewer PRIVATE
    capviewer_core
    capviewer_wayland
    imgui
    glfw
    ${GLESV2_LIBRARY}
    ${WAYLAND_CLIENT_LIBRARIES}
    ${ALSA_LIBRARIES}
    Threads::Threads
)
target_compile_definitions(capviewer PRIVATE GLFW_EXPOSE_NATIVE_WAYLAND)
target_compile_options(capviewer PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

cmake_minimum_required(VERSION 3.25)
project(PBRRenderLab LANGUAGES C CXX)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build configuration" FORCE)
endif()

include(cmake/Dependencies.cmake)
include(CTest)

function(renderlab_target_defaults target)
    target_compile_features(${target} PRIVATE cxx_std_20)
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
        target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

add_library(renderlab_cli STATIC src/cli.cpp)
target_include_directories(renderlab_cli PUBLIC src)
renderlab_target_defaults(renderlab_cli)

add_library(renderlab_geometry STATIC src/geometry.cpp src/scene_math.cpp)
target_include_directories(renderlab_geometry PUBLIC src)
target_link_libraries(renderlab_geometry PUBLIC renderlab_glm)
renderlab_target_defaults(renderlab_geometry)

add_executable(pbr_renderlab src/main.cpp src/renderer.cpp src/triangle.cpp
    src/demo_scene.cpp src/gpu.cpp src/geometry_smoke.cpp)
renderlab_target_defaults(pbr_renderlab)
target_compile_definitions(pbr_renderlab PRIVATE
    GLFW_INCLUDE_NONE
    RENDERLAB_BUILD_CONFIG="$<CONFIG>"
)
target_link_libraries(pbr_renderlab PRIVATE renderlab_cli renderlab_geometry renderlab_glad renderlab_imgui glfw)

set(runtime_dir "${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>")
set_target_properties(pbr_renderlab PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${runtime_dir}")
# Also synchronize a shader-only edit when the executable is already up to date.
add_custom_target(renderlab_assets
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${runtime_dir}/assets/shaders"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/triangle.vert"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/triangle.frag"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/geometry.vert"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/geometry.frag"
        "${runtime_dir}/assets/shaders"
    VERBATIM
)
add_dependencies(pbr_renderlab renderlab_assets)

if(BUILD_TESTING)
    add_executable(renderlab_geometry_tests tests/geometry_tests.cpp)
    renderlab_target_defaults(renderlab_geometry_tests)
    target_link_libraries(renderlab_geometry_tests PRIVATE renderlab_geometry)
    add_test(NAME geometry.math COMMAND renderlab_geometry_tests)
    add_executable(renderlab_cli_tests tests/cli_tests.cpp)
    renderlab_target_defaults(renderlab_cli_tests)
    target_link_libraries(renderlab_cli_tests PRIVATE renderlab_cli)
    add_test(NAME cli.logic COMMAND renderlab_cli_tests)
    add_test(NAME cli.help COMMAND pbr_renderlab --help)
endif()

cmake_minimum_required(VERSION 3.25)
project(PBRRenderLab LANGUAGES C CXX)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build configuration" FORCE)
endif()

include(CTest)
if(BUILD_TESTING AND CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    # GLFW uses Objective-C .m files and the native window probe uses Objective-C++ .mm.
    enable_language(OBJC OBJCXX)
endif()
include(cmake/Dependencies.cmake)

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

add_library(renderlab_geometry STATIC src/geometry.cpp src/scene_math.cpp src/pbr_layout.cpp)
target_include_directories(renderlab_geometry PUBLIC src)
target_link_libraries(renderlab_geometry PUBLIC renderlab_glm)
renderlab_target_defaults(renderlab_geometry)

add_library(renderlab_asset_codecs STATIC
    third_party/cgltf/implementation.c third_party/stb/implementation.c
    third_party/mikktspace/mikktspace.c)
target_include_directories(renderlab_asset_codecs SYSTEM PUBLIC
    third_party/cgltf third_party/stb third_party/mikktspace)
add_library(renderlab_import STATIC src/panorama.cpp src/asset_memory.cpp src/asset.cpp src/asset_image.cpp src/asset_tangents.cpp)
target_link_libraries(renderlab_import PUBLIC renderlab_geometry PRIVATE renderlab_asset_codecs)
renderlab_target_defaults(renderlab_import)

add_library(renderlab_renderer STATIC src/renderer.cpp src/triangle.cpp
    src/temporal_capture.cpp src/temporal_resolver.cpp src/temporal_smoke.cpp src/demo_scene.cpp src/gpu.cpp src/geometry_smoke.cpp
    src/asset_gpu.cpp src/asset_scene.cpp src/asset_smoke.cpp src/ownership_smoke.cpp
    src/pbr_scene.cpp src/lighting.cpp src/hdr.cpp src/hdr_smoke.cpp src/pbr_smoke.cpp
    src/environment.cpp src/ibl_lighting.cpp src/ibl_smoke.cpp src/shadow.cpp src/shadow_fit.cpp src/shadow_smoke.cpp src/benchmark.cpp src/memory_smoke.cpp)
add_custom_target(renderlab_version
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}"
        "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/generated/source_version.hpp"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/SourceVersion.cmake"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/generated/source_version.hpp"
    VERBATIM)
add_dependencies(renderlab_renderer renderlab_version)
target_include_directories(renderlab_renderer PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
renderlab_target_defaults(renderlab_renderer)
target_compile_definitions(renderlab_renderer PRIVATE
    GLFW_INCLUDE_NONE
    RENDERLAB_BUILD_CONFIG="$<CONFIG>"
)
target_link_libraries(renderlab_renderer PUBLIC renderlab_cli PRIVATE renderlab_import renderlab_glad renderlab_imgui glfw)
add_executable(pbr_renderlab src/main.cpp)
renderlab_target_defaults(pbr_renderlab)
add_dependencies(pbr_renderlab renderlab_version)
target_include_directories(pbr_renderlab PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(pbr_renderlab PRIVATE RENDERLAB_BUILD_CONFIG="$<CONFIG>")
target_link_libraries(pbr_renderlab PRIVATE renderlab_renderer)

set(runtime_dir "${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>")
set_target_properties(pbr_renderlab PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${runtime_dir}")
# Refresh independently of linker timestamps, including newly added runtime files.
add_custom_target(renderlab_assets
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets" "${runtime_dir}/assets"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${runtime_dir}/assets/licenses"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${glfw_SOURCE_DIR}/LICENSE.md" "${runtime_dir}/assets/licenses/GLFW.md"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${glm_SOURCE_DIR}/copying.txt" "${runtime_dir}/assets/licenses/GLM.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${imgui_SOURCE_DIR}/LICENSE.txt" "${runtime_dir}/assets/licenses/ImGui.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/third_party/cgltf/LICENSE" "${runtime_dir}/assets/licenses/cgltf.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb/LICENSE" "${runtime_dir}/assets/licenses/stb.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mikktspace/mikktspace.h" "${runtime_dir}/assets/licenses/mikktspace.h"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glad/LICENSE"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glad/CC0-1.0.txt"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glad/Apache-2.0.txt" "${runtime_dir}/assets/licenses"
    VERBATIM
)
add_dependencies(pbr_renderlab renderlab_assets)
include(cmake/Install.cmake)

if(BUILD_TESTING)
    if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
        foreach(probe IN ITEMS window_close window_resize window_temporal_edits window_temporal_freeze window_temporal_retry
                               window_temporal_budget_cut)
            add_executable(renderlab_${probe} tests/${probe}_macos.mm)
            set_target_properties(renderlab_${probe} PROPERTIES OBJCXX_STANDARD 20
                OBJCXX_STANDARD_REQUIRED ON OBJCXX_EXTENSIONS OFF RUNTIME_OUTPUT_DIRECTORY "${runtime_dir}")
            target_compile_options(renderlab_${probe} PRIVATE -Wall -Wextra -Wpedantic -fobjc-arc)
            target_link_libraries(renderlab_${probe} PRIVATE renderlab_renderer "-framework Cocoa")
            add_dependencies(renderlab_${probe} renderlab_assets)
        endforeach()
        target_link_libraries(renderlab_window_temporal_edits PRIVATE renderlab_imgui)
        target_link_libraries(renderlab_window_temporal_freeze PRIVATE renderlab_imgui renderlab_glad)
        target_link_libraries(renderlab_window_temporal_retry PRIVATE renderlab_imgui renderlab_glad)
        target_link_libraries(renderlab_window_temporal_budget_cut PRIVATE renderlab_imgui renderlab_glad)
    endif()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_test(NAME temporal.contract COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/temporal_contract.py")
    if(UNIX)
        add_test(NAME temporal.host_lock COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/host_lock_tests.py")
    endif()
    add_executable(renderlab_benchmark_tests tests/benchmark_tests.cpp src/benchmark.cpp)
    renderlab_target_defaults(renderlab_benchmark_tests)
    target_include_directories(renderlab_benchmark_tests PRIVATE src)
    target_link_libraries(renderlab_benchmark_tests PRIVATE renderlab_glad)
    add_test(NAME benchmark.report COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/benchmark_tests.py")
    add_test(NAME benchmark.query COMMAND renderlab_benchmark_tests)
    add_executable(renderlab_asset_memory_tests tests/asset_memory_tests.cpp)
    renderlab_target_defaults(renderlab_asset_memory_tests)
    target_link_libraries(renderlab_asset_memory_tests PRIVATE renderlab_import)
    add_test(NAME asset.memory COMMAND renderlab_asset_memory_tests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models")
    add_executable(renderlab_asset_tests tests/asset_tests.cpp)
    renderlab_target_defaults(renderlab_asset_tests)
    target_link_libraries(renderlab_asset_tests PRIVATE renderlab_import)
    add_test(NAME asset.import COMMAND renderlab_asset_tests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models")
    add_test(NAME asset.rejections COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/asset_rejections.py" $<TARGET_FILE:renderlab_asset_tests>
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/diagnostic/diagnostic.gltf")
    add_executable(renderlab_panorama_tests tests/panorama_tests.cpp)
    renderlab_target_defaults(renderlab_panorama_tests)
    target_link_libraries(renderlab_panorama_tests PRIVATE renderlab_import)
    add_test(NAME ibl.panorama COMMAND renderlab_panorama_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/environments/studio_small_09_1k.hdr")
    add_executable(renderlab_shadow_tests tests/shadow_tests.cpp src/shadow_fit.cpp)
    renderlab_target_defaults(renderlab_shadow_tests)
    target_link_libraries(renderlab_shadow_tests PRIVATE renderlab_glad renderlab_geometry)
    add_test(NAME shadow.fit COMMAND renderlab_shadow_tests)
    add_executable(renderlab_ibl_tests tests/ibl_tests.cpp)
    renderlab_target_defaults(renderlab_ibl_tests)
    target_link_libraries(renderlab_ibl_tests PRIVATE renderlab_geometry)
    add_test(NAME ibl.math COMMAND renderlab_ibl_tests)
    add_executable(renderlab_brdf_tests tests/brdf_tests.cpp)
    renderlab_target_defaults(renderlab_brdf_tests)
    target_link_libraries(renderlab_brdf_tests PRIVATE renderlab_geometry)
    add_test(NAME pbr.math COMMAND renderlab_brdf_tests)
    add_executable(renderlab_pbr_camera_tests tests/pbr_camera_tests.cpp)
    renderlab_target_defaults(renderlab_pbr_camera_tests)
    target_link_libraries(renderlab_pbr_camera_tests PRIVATE renderlab_geometry)
    add_test(NAME pbr.camera COMMAND renderlab_pbr_camera_tests)
    add_executable(renderlab_geometry_tests tests/geometry_tests.cpp)
    renderlab_target_defaults(renderlab_geometry_tests)
    target_link_libraries(renderlab_geometry_tests PRIVATE renderlab_geometry)
    add_test(NAME geometry.math COMMAND renderlab_geometry_tests)
    add_executable(renderlab_cli_tests tests/cli_tests.cpp)
    renderlab_target_defaults(renderlab_cli_tests)
    target_link_libraries(renderlab_cli_tests PRIVATE renderlab_cli)
    add_test(NAME cli.logic COMMAND renderlab_cli_tests)
    add_test(NAME cli.version COMMAND pbr_renderlab --version)
    set_tests_properties(cli.version PROPERTIES PASS_REGULAR_EXPRESSION "build_config=$<CONFIG>")
    add_test(NAME cli.help COMMAND pbr_renderlab --help)
endif()

# The executable locates assets relative to its own path on both platforms.
install(TARGETS pbr_renderlab RUNTIME DESTINATION .)
install(FILES "${PROJECT_SOURCE_DIR}/docs/RUN_PACKAGE.md" DESTINATION .)

function(renderlab_install_assets directory)
    set(files)
    foreach(name IN LISTS ARGN)
        list(APPEND files "${PROJECT_SOURCE_DIR}/assets/${directory}/${name}")
    endforeach()
    install(FILES ${files} DESTINATION "assets/${directory}")
endfunction()

renderlab_install_assets(shaders
    triangle.vert triangle.frag geometry.vert geometry.frag material.vert material.frag
    present.vert present.frag motion_view.frag temporal_resolve.frag temporal_reasons.frag ibl_bake.vert ibl_bake.frag environment_background.frag
    shadow_depth.vert shadow_depth.frag shadow_preview.frag)
renderlab_install_assets(models/WaterBottle WaterBottle.glb CC0-1.0.txt Upstream-README.md)
renderlab_install_assets(models/diagnostic diagnostic.gltf diagnostic.bin diagnostic.glb
    varying.gltf varying.bin seam.gltf seam.bin seam.glb channels.png normal.png
    diagonal.png flat.png gray.jpg)
renderlab_install_assets(environments studio_small_09_1k.hdr CC0-1.0.txt SOURCE.md)

install(FILES "${glfw_SOURCE_DIR}/LICENSE.md" DESTINATION assets/licenses RENAME GLFW.md)
install(FILES "${glm_SOURCE_DIR}/copying.txt" DESTINATION assets/licenses RENAME GLM.txt)
install(FILES "${imgui_SOURCE_DIR}/LICENSE.txt" DESTINATION assets/licenses RENAME ImGui.txt)
install(FILES "${PROJECT_SOURCE_DIR}/third_party/cgltf/LICENSE" DESTINATION assets/licenses RENAME cgltf.txt)
install(FILES "${PROJECT_SOURCE_DIR}/third_party/stb/LICENSE" DESTINATION assets/licenses RENAME stb.txt)
install(FILES "${PROJECT_SOURCE_DIR}/third_party/mikktspace/mikktspace.h" DESTINATION assets/licenses)
install(FILES "${PROJECT_SOURCE_DIR}/third_party/glad/LICENSE"
    "${PROJECT_SOURCE_DIR}/third_party/glad/CC0-1.0.txt"
    "${PROJECT_SOURCE_DIR}/third_party/glad/Apache-2.0.txt" DESTINATION assets/licenses)

if(MSVC)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
    set(CMAKE_INSTALL_DEBUG_LIBRARIES FALSE)
    set(CMAKE_INSTALL_DEBUG_LIBRARIES_ONLY FALSE)
    set(CMAKE_INSTALL_UCRT_LIBRARIES FALSE)
    include(InstallRequiredSystemLibraries)
    # VS 2022 REDIST list permits unmodified release CRT files from this directory.
    # Windows 10/11 provides the Universal CRT. Debug CRT files are developer tools.
    set(renderlab_crt ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS})
    list(FILTER renderlab_crt INCLUDE REGEX "/Microsoft[.]VC[0-9]+[.]CRT/[^/]+[.]dll$")
    if(NOT renderlab_crt)
        message(FATAL_ERROR "Cannot locate Visual Studio's x64 redistributable release CRT")
    endif()
    install(FILES ${renderlab_crt} DESTINATION . CONFIGURATIONS Release RelWithDebInfo MinSizeRel)
    install(FILES "${PROJECT_SOURCE_DIR}/docs/MSVC-Runtime.txt" DESTINATION assets/licenses
        CONFIGURATIONS Release RelWithDebInfo MinSizeRel)
endif()

if(RENDERLAB_CANDIDATE_SOURCE)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    # Capture the actual x64 redistributables selected by the installed toolchain.
    set(crt_json "")
    foreach(runtime IN LISTS renderlab_crt)
        file(SHA256 "${runtime}" runtime_hash)
        get_filename_component(runtime_name "${runtime}" NAME)
        string(APPEND crt_json ",\"${runtime_name}\":\"${runtime_hash}\"")
    endforeach()
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/candidate-crt.json.inc" "${crt_json}")
    add_custom_command(TARGET pbr_renderlab POST_BUILD
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tools/runtime_provenance.py" "${CMAKE_CURRENT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" "-DEXE=$<TARGET_FILE:pbr_renderlab>"
            "-DREVISION=${RENDERLAB_CANDIDATE_SOURCE}" "-DCONFIG=$<CONFIG>"
            "-DCOMPILER=${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}"
            "-DDEPS=${CMAKE_CURRENT_BINARY_DIR}/candidate-deps.json"
            "-DCRT_RECEIPT=${CMAKE_CURRENT_BINARY_DIR}/candidate-crt.json.inc"
            "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/candidate-link-$<CONFIG>.json"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CandidateLink.cmake" VERBATIM)
endif()

if(BUILD_TESTING AND RENDERLAB_CANDIDATE_SOURCE)
    add_executable(renderlab_package_wrong_version tests/package_wrong_version.cpp)
    renderlab_target_defaults(renderlab_package_wrong_version)
    target_compile_definitions(renderlab_package_wrong_version PRIVATE RENDERLAB_BUILD_CONFIG="$<CONFIG>")
    add_test(NAME package.provenance COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/package_provenance.py" "${CMAKE_CURRENT_BINARY_DIR}"
        "$<CONFIG>" "$<TARGET_FILE:renderlab_package_wrong_version>")
    set_tests_properties(package.provenance PROPERTIES ENVIRONMENT "PYTHONUTF8=1")
endif()

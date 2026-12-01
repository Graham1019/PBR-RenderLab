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
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/MSVC-Runtime.txt" CONTENT [=[
Microsoft Visual C++ Runtime
The unmodified Microsoft runtime DLLs in the Windows Release distribution
come from the x64 Microsoft.VC*.CRT directory of Visual Studio 2022.
The applicable Visual Studio Software License Terms and REDIST list govern redistribution.
https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution
https://visualstudio.microsoft.com/license-terms/
]=])
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/generated/MSVC-Runtime.txt" DESTINATION assets/licenses
        CONFIGURATIONS Release RelWithDebInfo MinSizeRel)
endif()

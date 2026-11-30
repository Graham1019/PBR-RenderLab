include(FetchContent)

# Archive URLs contain the peeled upstream release commits. URL_HASH checks the
# download before extraction; explicit source overrides are documented separately.
FetchContent_Declare(glfw
    URL https://codeload.github.com/glfw/glfw/tar.gz/7b6aead9fb88b3623e3b3725ebb42670cbe4c579
    URL_HASH SHA256=169d49096e339caabbc12e1762273c5cb9130a535a282ba46cf5c14ab6e55694
    SYSTEM
)
FetchContent_Declare(glm
    URL https://codeload.github.com/g-truc/glm/tar.gz/0af55ccecd98d4e5a8d1fad7de25ba429d60e863
    URL_HASH SHA256=e7f187d83523f505eb38dd25d297ea6c0d4ed856d733e808f18253f5a8fa88a0
    SOURCE_SUBDIR glm/detail # Header-only use; skip the upstream library build.
)
FetchContent_Declare(imgui
    URL https://codeload.github.com/ocornut/imgui/tar.gz/6d910d5487d11ca567b61c7824b0c78c569d62f0
    URL_HASH SHA256=b715a3226320aaebaea79dc6af6405ae37cdcb479817fddaef12a17d8bd15a3a
)

set(GLFW_BUILD_EXAMPLES OFF)
set(GLFW_BUILD_TESTS OFF)
set(GLFW_BUILD_DOCS OFF)
set(GLFW_INSTALL OFF)
FetchContent_MakeAvailable(glfw glm imgui)

add_library(renderlab_glm INTERFACE)
target_include_directories(renderlab_glm SYSTEM INTERFACE "${glm_SOURCE_DIR}")

add_library(renderlab_glad STATIC third_party/glad/src/gl.c)
target_include_directories(renderlab_glad SYSTEM PUBLIC third_party/glad/include)

add_library(renderlab_imgui STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp"
)
target_include_directories(renderlab_imgui SYSTEM PUBLIC
    "${imgui_SOURCE_DIR}"
    "${imgui_SOURCE_DIR}/backends"
)
target_compile_definitions(renderlab_imgui PRIVATE GLFW_INCLUDE_NONE)
target_link_libraries(renderlab_imgui PRIVATE glfw ${CMAKE_DL_LIBS})

# WebGPU backend tests: a wasm page run in headless Chromium by run.mjs (npm test in this folder).
add_executable(plr_webgpu_tests webgpu_tests.cpp)
target_link_libraries(plr_webgpu_tests PRIVATE plr::plr plr::testing)
plr_add_web_shaders(plr_webgpu_tests MOUNT /shaders OUT ${CMAKE_CURRENT_BINARY_DIR}/shaders
    SRC ${CMAKE_CURRENT_SOURCE_DIR}/../shaders FILES test.vert test.frag blend.frag fill.comp rounds.comp)
set_property(TARGET plr_webgpu_tests APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../golden/gl_triangle.png)
target_link_options(plr_webgpu_tests PRIVATE
    # The OpenGL golden images: WebGPU must render the same picture.
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/../golden@/golden"
    "SHELL:--shell-file ${PROJECT_SOURCE_DIR}/web/shell.html"
    -sEXPORTED_RUNTIME_METHODS=UTF8ToString)
set_target_properties(plr_webgpu_tests PROPERTIES SUFFIX ".html")

function(darling_add_example name)
    add_executable(${name} ${name}/main.cpp)
    darling_compile_shaders(${name} ${CMAKE_CURRENT_BINARY_DIR}/generated/${name}
                            ${CMAKE_CURRENT_SOURCE_DIR}/${name} ${ARGN})
    target_link_libraries(${name} PRIVATE darling::darling)
endfunction()

if(NOT EMSCRIPTEN)
    darling_add_example(triangle triangle.vert triangle.frag)
endif()

# Desktop: the viewer compiles its shaders at runtime (hot reload).
# Web: shaders are compiled at build time to WGSL and preloaded at /shaders.
add_executable(viewer viewer/main.cpp)
target_link_libraries(viewer PRIVATE darling::darling)
if(EMSCRIPTEN)
    target_compile_definitions(viewer PRIVATE DARLING_VIEWER_SHADERS="/shaders")
    darling_add_web_shaders(viewer MOUNT /shaders OUT ${CMAKE_CURRENT_BINARY_DIR}/viewer-shaders
        SRC ${CMAKE_CURRENT_SOURCE_DIR}/viewer INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/viewer
        FILES viewer.vert viewer.frag)
    set_target_properties(viewer PROPERTIES SUFFIX ".html")
    target_link_options(viewer PRIVATE "SHELL:--shell-file ${PROJECT_SOURCE_DIR}/web/shell.html")
else()
    target_compile_definitions(viewer PRIVATE DARLING_VIEWER_SHADERS="${CMAKE_CURRENT_SOURCE_DIR}/viewer")
endif()

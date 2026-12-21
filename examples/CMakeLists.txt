function(plr_add_example name)
    add_executable(${name} ${name}/main.cpp)
    plr_compile_shaders(${name} ${CMAKE_CURRENT_BINARY_DIR}/generated/${name}
                            ${CMAKE_CURRENT_SOURCE_DIR}/${name} ${ARGN})
    target_link_libraries(${name} PRIVATE plr::plr)
endfunction()

if(NOT EMSCRIPTEN)
    plr_add_example(triangle triangle.vert triangle.frag)
endif()

# Desktop: the viewer compiles its shaders at runtime (hot reload).
# Web: shaders are compiled at build time to WGSL and preloaded at /shaders.
add_executable(viewer viewer/main.cpp)
target_link_libraries(viewer PRIVATE plr::plr)
if(EMSCRIPTEN)
    target_compile_definitions(viewer PRIVATE PLR_VIEWER_SHADERS="/shaders")
    plr_add_web_shaders(viewer MOUNT /shaders OUT ${CMAKE_CURRENT_BINARY_DIR}/viewer-shaders
        SRC ${CMAKE_CURRENT_SOURCE_DIR}/viewer INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/viewer
        FILES viewer.vert viewer.frag axes.frag grid.vert grid.frag)
    set_target_properties(viewer PROPERTIES SUFFIX ".html")
    target_link_options(viewer PRIVATE "SHELL:--shell-file ${PROJECT_SOURCE_DIR}/web/shell.html")
else()
    target_compile_definitions(viewer PRIVATE PLR_VIEWER_SHADERS="${CMAKE_CURRENT_SOURCE_DIR}/viewer")
endif()

# first-app: the example built in docs/first-app.md (desktop and web).
add_executable(first-app first-app/main.cpp)
target_link_libraries(first-app PRIVATE plr::plr)
if(EMSCRIPTEN)
    target_compile_definitions(first-app PRIVATE FIRST_APP_SHADERS="/shaders")
    plr_add_web_shaders(first-app MOUNT /shaders OUT ${CMAKE_CURRENT_BINARY_DIR}/first-app-shaders
        SRC ${CMAKE_CURRENT_SOURCE_DIR}/first-app FILES pattern.comp show.vert show.frag)
    set_target_properties(first-app PROPERTIES SUFFIX ".html")
    target_link_options(first-app PRIVATE "SHELL:--shell-file ${PROJECT_SOURCE_DIR}/web/shell.html")
else()
    target_compile_definitions(first-app PRIVATE FIRST_APP_SHADERS="${CMAKE_CURRENT_SOURCE_DIR}/first-app")
endif()

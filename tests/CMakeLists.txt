find_package(doctest REQUIRED)
# Every test binary links doctest; the ones without a custom main() define
# DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN themselves.
link_libraries(doctest::doctest)

add_executable(plr_tests main.cpp)
target_link_libraries(plr_tests PRIVATE plr::plr)
add_test(NAME plr_tests COMMAND plr_tests)

if(PLR_BUILD_OPENGL AND NOT EMSCRIPTEN)
    # Needs a display; skips (exit 77) when no GL 4.3 context can be created.
    add_executable(plr_gl_tests gl_tests.cpp)
    plr_compile_shaders(plr_gl_tests ${CMAKE_CURRENT_BINARY_DIR}/generated
        ${CMAKE_CURRENT_SOURCE_DIR}/shaders test.vert test.frag blend.frag fill.comp)
    target_include_directories(plr_gl_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/rhi/opengl)
    target_link_libraries(plr_gl_tests PRIVATE plr::plr plr::testing)
    # References live in the source tree; failures write *.actual.png / *.diff.png to the build tree.
    target_compile_definitions(plr_gl_tests PRIVATE
        PLR_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
        PLR_GOLDEN_OUT="${CMAKE_CURRENT_BINARY_DIR}/golden-out")
    add_test(NAME plr_gl_tests COMMAND plr_gl_tests)
    set_tests_properties(plr_gl_tests PROPERTIES SKIP_RETURN_CODE 77)
endif()

if(TARGET plr AND PLR_BUILD_OPENGL AND NOT EMSCRIPTEN)
    add_executable(plr_shader_tests shader_tests.cpp)
    target_link_libraries(plr_shader_tests PRIVATE plr::plr)
    add_test(NAME plr_shader_tests COMMAND plr_shader_tests)
endif()

add_executable(plr_core_tests core_tests.cpp)
target_link_libraries(plr_core_tests PRIVATE plr::plr)
target_compile_definitions(plr_core_tests PRIVATE PLR_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME plr_core_tests COMMAND plr_core_tests)

add_executable(plr_touch_tests touch_tests.cpp)
target_link_libraries(plr_touch_tests PRIVATE plr::plr)
add_test(NAME plr_touch_tests COMMAND plr_touch_tests)

# plr::ui layout helpers, headless (ImGui context without a window or renderer).
if(NOT EMSCRIPTEN)
    add_executable(plr_ui_tests ui_tests.cpp)
    target_link_libraries(plr_ui_tests PRIVATE plr::plr)
    add_test(NAME plr_ui_tests COMMAND plr_ui_tests)
endif()

# Every shader in the engine compiles for both backends (GLSL 430 and, with Naga, WGSL).
if(COMMAND plr_add_shader_check)
    plr_add_shader_check(tests SRC ${CMAKE_CURRENT_SOURCE_DIR}/shaders FILES test.vert test.frag blend.frag fill.comp rounds.comp)
    plr_add_shader_check(triangle SRC ${PROJECT_SOURCE_DIR}/examples/triangle FILES triangle.vert triangle.frag)
    plr_add_shader_check(viewer SRC ${PROJECT_SOURCE_DIR}/examples/viewer
        INCLUDES ${PROJECT_SOURCE_DIR}/examples/viewer
        FILES viewer.vert viewer.frag axes.frag grid.vert grid.frag)
    plr_add_shader_check(first-app SRC ${PROJECT_SOURCE_DIR}/examples/first-app
        FILES pattern.comp show.vert show.frag)
endif()

# Whole-app render tests: frame N of an example, captured headlessly and compared with a golden PNG.
if(COMMAND plr_add_render_test AND TARGET viewer AND TARGET first-app)
    plr_add_render_test(viewer APP viewer FRAME 5 GOLDEN_DIR ${CMAKE_CURRENT_SOURCE_DIR}/golden)
    plr_add_render_test(first-app APP first-app FRAME 30 GOLDEN_DIR ${CMAKE_CURRENT_SOURCE_DIR}/golden)
endif()

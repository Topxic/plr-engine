add_executable(darling_tests main.cpp)
target_link_libraries(darling_tests PRIVATE darling::darling)
add_test(NAME darling_tests COMMAND darling_tests)

if(DARLING_BUILD_OPENGL AND NOT EMSCRIPTEN)
    # Needs a display; skips (exit 77) when no GL 4.3 context can be created.
    add_executable(darling_gl_tests gl_tests.cpp)
    darling_compile_shaders(darling_gl_tests ${CMAKE_CURRENT_BINARY_DIR}/generated
        ${CMAKE_CURRENT_SOURCE_DIR}/shaders test.vert test.frag fill.comp)
    target_include_directories(darling_gl_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/rhi/opengl)
    target_link_libraries(darling_gl_tests PRIVATE darling::darling)
    add_test(NAME darling_gl_tests COMMAND darling_gl_tests)
    set_tests_properties(darling_gl_tests PROPERTIES SKIP_RETURN_CODE 77)
endif()

if(TARGET darling AND DARLING_BUILD_OPENGL AND NOT EMSCRIPTEN)
    add_executable(darling_shader_tests shader_tests.cpp)
    target_link_libraries(darling_shader_tests PRIVATE darling::darling)
    add_test(NAME darling_shader_tests COMMAND darling_shader_tests)
endif()

add_executable(darling_core_tests core_tests.cpp)
target_link_libraries(darling_core_tests PRIVATE darling::darling)
target_compile_definitions(darling_core_tests PRIVATE DARLING_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME darling_core_tests COMMAND darling_core_tests)

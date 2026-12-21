# plr::testing: helpers for render tests (golden-image comparison). Used by the engine's own tests
# and by projects that embed the engine (showcases), so it is built whenever either asks for it.
find_package(stb REQUIRED)
add_library(plr_testing STATIC src/GoldenImage.cpp)
add_library(plr::testing ALIAS plr_testing)
target_include_directories(plr_testing PUBLIC include)
target_compile_features(plr_testing PUBLIC cxx_std_20)
target_link_libraries(plr_testing PRIVATE stb::stb)

if(NOT EMSCRIPTEN)
    # Compares frames captured with PLR_CAPTURE_FRAME against golden PNGs (plr_add_render_test).
    add_executable(plr-golden tools/plr-golden.cpp)
    target_link_libraries(plr-golden PRIVATE plr_testing)
    set_target_properties(plr-golden PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools/golden)
endif()

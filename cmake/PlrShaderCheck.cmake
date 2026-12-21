# plr_add_shader_check(<name> SRC <dir> [INCLUDES <dirs>...] FILES <names...>)
#
# Adds one ctest per shader that compiles it the way both backends will at runtime/build time:
# GLSL 450 -> SPIR-V + reflection, SPIR-V -> GLSL 430 (OpenGL), and, when Naga is found,
# SPIR-V -> WGSL (WebGPU). A shader that only breaks the web build is caught on the desktop.
#
# Needs the plr-shaderc target (desktop build with PLR_BUILD_OPENGL). Naga is looked up like in
# PlrWebShaders.cmake: -DPLR_NAGA, then NAGA_HOME/bin, then PATH. Without it the WGSL step is
# skipped with a note in the test output.
find_program(PLR_NAGA naga HINTS $ENV{NAGA_HOME}/bin)
set(_plr_shader_check_script ${CMAKE_CURRENT_LIST_DIR}/PlrShaderCheckRun.cmake)

function(plr_add_shader_check name)
    cmake_parse_arguments(A "" "SRC" "INCLUDES;FILES" ${ARGN})
    if(NOT TARGET plr-shaderc)
        message(WARNING "plr_add_shader_check(${name}): plr-shaderc is not built, no checks added")
        return()
    endif()
    string(REPLACE ";" "|" includes "${A_INCLUDES}") # list separator survives the -D argument
    foreach(file IN LISTS A_FILES)
        add_test(NAME "shader:${name}/${file}"
            COMMAND ${CMAKE_COMMAND}
                -DSHADERC=$<TARGET_FILE:plr-shaderc>
                -DNAGA=${PLR_NAGA}
                -DSHADER=${A_SRC}/${file}
                -DINCLUDES=${includes}
                -DOUT=${CMAKE_CURRENT_BINARY_DIR}/shader-check/${name}/${file}
                -P ${_plr_shader_check_script})
        set_tests_properties("shader:${name}/${file}" PROPERTIES LABELS shader)
    endforeach()
endfunction()

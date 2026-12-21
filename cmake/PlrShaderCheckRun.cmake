# Runs one shader check; called by the tests plr_add_shader_check() adds (cmake -P).
# Inputs: SHADERC, NAGA (may be empty or *-NOTFOUND), SHADER, INCLUDES ("|"-separated), OUT.
get_filename_component(out_dir ${OUT} DIRECTORY)
file(MAKE_DIRECTORY ${out_dir})

set(include_args)
if(INCLUDES)
    string(REPLACE "|" ";" include_list "${INCLUDES}")
    foreach(dir IN LISTS include_list)
        list(APPEND include_args -I ${dir})
    endforeach()
endif()

execute_process(COMMAND ${SHADERC} ${SHADER} ${include_args} --check-glsl430 -o ${OUT}
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "GLSL/SPIR-V/GLSL 430 failed for ${SHADER}:\n${out}${err}")
endif()

if(NOT NAGA OR NAGA MATCHES "NOTFOUND$")
    message(STATUS "naga not found: WGSL step skipped for ${SHADER}")
    return()
endif()
# Same flags as the web build (PlrWebShaders.cmake).
execute_process(COMMAND ${NAGA} --keep-coordinate-space ${OUT}.spv ${OUT}.wgsl
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "SPIR-V -> WGSL (Naga) failed for ${SHADER}:\n${out}${err}")
endif()

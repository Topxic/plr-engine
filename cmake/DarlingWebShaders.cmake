# darling_add_web_shaders(<target> MOUNT <vfs dir> OUT <dir> SRC <dir> [INCLUDES <dirs>...] FILES <names...>)
#
# Web builds ship no shader compiler: every shader is compiled at build time with darling-shaderc
# (GLSL -> SPIR-V + block reflection JSON) and Naga (SPIR-V -> WGSL), and the results are preloaded
# into the wasm virtual file system at MOUNT, next to the path the app passes to
# ReloadableShader (<shader>.wgsl / <shader>.json).
#
# Tools are looked up in this order: -DDARLING_SHADERC / -DDARLING_NAGA, then the environment
# (NAGA_HOME/bin), then a desktop build of the engine (build/desktop-release/tools/shaderc).
find_program(DARLING_SHADERC darling-shaderc
    HINTS ${DARLING_ENGINE_DIR}/build/desktop-release/tools/shaderc
          ${DARLING_ENGINE_DIR}/build/desktop-debug/tools/shaderc
          ${CMAKE_CURRENT_LIST_DIR}/../build/desktop-release/tools/shaderc)
find_program(DARLING_NAGA naga HINTS $ENV{NAGA_HOME}/bin)

function(darling_add_web_shaders target)
    cmake_parse_arguments(A "" "MOUNT;OUT;SRC" "INCLUDES;FILES" ${ARGN})
    if(NOT DARLING_SHADERC)
        message(FATAL_ERROR "darling-shaderc not found. Build the desktop preset of darling-engine "
                            "first (cmake --build --preset desktop-release) or pass -DDARLING_SHADERC=...")
    endif()
    if(NOT DARLING_NAGA)
        message(FATAL_ERROR "naga not found. Install naga-cli (cargo install naga-cli) and set "
                            "NAGA_HOME, or pass -DDARLING_NAGA=/path/to/naga")
    endif()

    set(include_args)
    set(deps)
    foreach(dir IN LISTS A_INCLUDES)
        list(APPEND include_args -I ${dir})
        file(GLOB glsl_includes CONFIGURE_DEPENDS ${dir}/*.glsl)
        list(APPEND deps ${glsl_includes})
    endforeach()

    file(MAKE_DIRECTORY ${A_OUT})
    set(outputs)
    foreach(name IN LISTS A_FILES)
        set(base ${A_OUT}/${name})
        add_custom_command(
            OUTPUT ${base}.wgsl ${base}.json
            COMMAND ${DARLING_SHADERC} ${A_SRC}/${name} ${include_args} -o ${base}
            # Shaders are written for OpenGL clip space (y up), which is also WebGPU's.
            COMMAND ${DARLING_NAGA} --keep-coordinate-space ${base}.spv ${base}.wgsl
            DEPENDS ${A_SRC}/${name} ${deps}
            COMMENT "Compiling ${name} to WGSL"
            VERBATIM)
        list(APPEND outputs ${base}.wgsl ${base}.json)
    endforeach()
    add_custom_target(${target}_shaders DEPENDS ${outputs})
    add_dependencies(${target} ${target}_shaders)
    # The shaders are packaged by --preload-file at link time, so a changed shader must relink.
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS ${outputs})
    target_link_options(${target} PRIVATE "SHELL:--preload-file ${A_OUT}@${A_MOUNT}")
endfunction()

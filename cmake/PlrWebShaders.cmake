# plr_add_web_shaders(<target> MOUNT <vfs dir> OUT <dir> SRC <dir> [INCLUDES <dirs>...] FILES <names...>)
#
# Web builds ship no shader compiler: every shader is compiled at build time with plr-shaderc
# (GLSL -> SPIR-V + block reflection JSON, and GLSL ES for WebGL 2) and Naga (SPIR-V -> WGSL), and
# the results are preloaded
# into the wasm virtual file system at MOUNT, next to the path the app passes to
# ReloadableShader (<shader>.wgsl / <shader>.essl / <shader>.json).
#
# Tools are looked up in this order: -DPLR_SHADERC / -DPLR_NAGA, then the environment
# (NAGA_HOME/bin), then a desktop build of the engine (build/desktop-release/tools/shaderc).
find_program(PLR_SHADERC plr-shaderc
    HINTS ${PLR_ENGINE_DIR}/build/desktop-release/tools/shaderc
          ${PLR_ENGINE_DIR}/build/desktop-debug/tools/shaderc
          ${CMAKE_CURRENT_LIST_DIR}/../build/desktop-release/tools/shaderc)
find_program(PLR_NAGA naga HINTS $ENV{NAGA_HOME}/bin)

function(plr_add_web_shaders target)
    cmake_parse_arguments(A "" "MOUNT;OUT;SRC" "INCLUDES;FILES" ${ARGN})
    if(NOT PLR_SHADERC)
        message(FATAL_ERROR "plr-shaderc not found. Build the desktop preset of plr-engine "
                            "first (cmake --build --preset desktop-release) or pass -DPLR_SHADERC=...")
    endif()
    if(NOT PLR_NAGA)
        message(FATAL_ERROR "naga not found. Install naga-cli (cargo install naga-cli) and set "
                            "NAGA_HOME, or pass -DPLR_NAGA=/path/to/naga")
    endif()

    set(include_args)
    set(deps)
    foreach(dir IN LISTS A_INCLUDES)
        list(APPEND include_args -I ${dir})
        file(GLOB_RECURSE glsl_includes CONFIGURE_DEPENDS ${dir}/*.glsl)
        list(APPEND deps ${glsl_includes})
    endforeach()

    set(fix_id ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/PlrWgslWorkGroupId.cmake)
    file(MAKE_DIRECTORY ${A_OUT})
    set(outputs)
    foreach(name IN LISTS A_FILES)
        set(base ${A_OUT}/${name})
        get_filename_component(base_dir ${base} DIRECTORY)
        set(essl)
        if(NOT name MATCHES "\\.comp$") # WebGL 2 has no compute shaders
            set(essl ${base}.essl)
        endif()
        add_custom_command(
            OUTPUT ${base}.wgsl ${base}.json ${essl}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${base_dir}
            COMMAND ${PLR_SHADERC} ${A_SRC}/${name} ${include_args} -o ${base}
            # Shaders are written for OpenGL clip space (y up), which is also WebGPU's.
            COMMAND ${PLR_NAGA} --keep-coordinate-space ${base}.spv ${base}.wgsl
            COMMAND ${CMAKE_COMMAND} -DWGSL=${base}.wgsl -P ${fix_id}
            DEPENDS ${A_SRC}/${name} ${deps} ${PLR_SHADERC} ${fix_id}
            COMMENT "Compiling ${name} to WGSL"
            VERBATIM)
        list(APPEND outputs ${base}.wgsl ${base}.json ${essl})
    endforeach()
    add_custom_target(${target}_shaders DEPENDS ${outputs})
    add_dependencies(${target} ${target}_shaders)
    # The shaders are packaged by --preload-file at link time, so a changed shader must relink.
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS ${outputs})
    target_link_options(${target} PRIVATE "SHELL:--preload-file ${A_OUT}@${A_MOUNT}")
endfunction()

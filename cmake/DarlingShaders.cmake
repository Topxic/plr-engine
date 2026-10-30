# darling_compile_shaders(<target> <out_dir> <src_dir> <shader files...>)
# Compiles Vulkan-style GLSL to SPIR-V headers (k_<name>_<ext>) at build time and adds them to
# <target>. SPIRV-Cross/WGSL steps come later (plan §6).
find_program(GLSLANG_VALIDATOR glslangValidator REQUIRED)

function(darling_compile_shaders target out_dir src_dir)
    file(MAKE_DIRECTORY ${out_dir})
    set(spv)
    foreach(src IN LISTS ARGN)
        get_filename_component(file ${src} NAME)
        string(REPLACE "." "_" var ${file})
        set(out ${out_dir}/${file}.spv.h)
        add_custom_command(OUTPUT ${out}
            COMMAND ${GLSLANG_VALIDATOR} -V --vn k_${var} -o ${out} ${src_dir}/${src}
            DEPENDS ${src_dir}/${src}
            COMMENT "Compiling ${src} to SPIR-V")
        list(APPEND spv ${out})
    endforeach()
    target_sources(${target} PRIVATE ${spv})
    target_include_directories(${target} PRIVATE ${out_dir})
endfunction()

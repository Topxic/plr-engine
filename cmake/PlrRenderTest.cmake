# plr_add_render_test(<name> APP <target> FRAME <n> GOLDEN_DIR <dir>
#                     [DT <seconds>] [TOLERANCE <0-255>] [MAX_MISMATCH <0-1>] [TIMEOUT <seconds>]
#                     [WORKING_DIRECTORY <dir>] [ENVIRONMENT <VAR=value>...] [REFERENCE <name>])
#
# Regression test for a whole app, without changing the app: runs <target> with
#   PLR_FIXED_DT=<DT> (default 1/60), PLR_CAPTURE_FRAME=<n> and PLR_CAPTURE_OUT=<build>/<name>.pam
# so the desktop platform writes frame n's scene viewport image and exits, then compares it with
# <GOLDEN_DIR>/<name>.png using plr-golden. PLR_UPDATE_GOLDEN=1 writes the reference instead.
# REFERENCE compares with <GOLDEN_DIR>/<REFERENCE>.png, which belongs to another test and is then
# never written by this one: a second way to compute the same picture must match the first, for
# example ENVIRONMENT PLR_NO_COMPUTE=1 for the fragment shaders an app uses on WebGL 2.
# The app runs in an empty folder, so a saved imgui.ini cannot change the layout.
#
# Needs an OpenGL 4.3 context: run ctest under Xvfb with Mesa llvmpipe, like the GL tests
# (LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a ctest). References should be rendered the same way.

function(plr_add_render_test name)
    cmake_parse_arguments(A "" "APP;FRAME;GOLDEN_DIR;DT;TOLERANCE;MAX_MISMATCH;TIMEOUT;WORKING_DIRECTORY;REFERENCE" "ENVIRONMENT" ${ARGN})
    if(NOT TARGET plr-golden)
        message(WARNING "plr_add_render_test(${name}): plr-golden is not built (enable PLR_BUILD_TESTING_SUPPORT)")
        return()
    endif()
    if(NOT A_DT)
        set(A_DT 0.0166667)
    endif()
    if(NOT A_TOLERANCE)
        set(A_TOLERANCE 2)
    endif()
    if(NOT A_MAX_MISMATCH)
        set(A_MAX_MISMATCH 0.001)
    endif()
    string(REPLACE ";" "|" environment "${A_ENVIRONMENT}") # list separator survives the -D argument
    set(work ${CMAKE_CURRENT_BINARY_DIR}/render-tests/${name})
    add_test(NAME "render:${name}"
        COMMAND ${CMAKE_COMMAND}
            -DAPP=$<TARGET_FILE:${A_APP}>
            -DGOLDEN=$<TARGET_FILE:plr-golden>
            -DNAME=${name}
            -DFRAME=${A_FRAME}
            -DDT=${A_DT}
            -DGOLDEN_DIR=${A_GOLDEN_DIR}
            -DWORK=${work}
            -DENVIRONMENT=${environment}
            -DREFERENCE=${A_REFERENCE}
            -DTOLERANCE=${A_TOLERANCE}
            -DMAX_MISMATCH=${A_MAX_MISMATCH}
            -P ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/PlrRenderTestRun.cmake)
    set_tests_properties("render:${name}" PROPERTIES LABELS render)
    if(A_TIMEOUT)
        set_tests_properties("render:${name}" PROPERTIES TIMEOUT ${A_TIMEOUT})
    endif()
endfunction()

# Runs one render test; called by the tests plr_add_render_test() adds (cmake -P).
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
set(capture ${WORK}/${NAME}.pam)

execute_process(
    COMMAND ${CMAKE_COMMAND} -E env PLR_FIXED_DT=${DT} PLR_CAPTURE_FRAME=${FRAME} PLR_CAPTURE_OUT=${capture}
            ${APP}
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT EXISTS ${capture})
    message(FATAL_ERROR "${NAME}: the app did not capture frame ${FRAME} (exit ${rc}):\n${out}${err}")
endif()

execute_process(
    COMMAND ${GOLDEN} ${capture} ${GOLDEN_DIR} ${NAME} ${WORK}
            --tolerance ${TOLERANCE} --max-mismatch ${MAX_MISMATCH}
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
message("${out}${err}")
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "${NAME}: frame ${FRAME} does not match ${GOLDEN_DIR}/${NAME}.png")
endif()

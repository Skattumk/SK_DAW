# Applies PATCH in the current directory. Does nothing if it is already applied.
find_package(Git REQUIRED)
execute_process(COMMAND ${GIT_EXECUTABLE} apply --reverse --check ${PATCH}
    RESULT_VARIABLE notApplied OUTPUT_QUIET ERROR_QUIET)

if(notApplied)
    execute_process(COMMAND ${GIT_EXECUTABLE} apply ${PATCH} COMMAND_ERROR_IS_FATAL ANY)
endif()

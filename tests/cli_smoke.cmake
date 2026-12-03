# Runs the real calc program with piped input and checks what it prints.
# CTest calls it as: cmake -DCALC=<program> -DWORK_DIR=<scratch directory> -P cli_smoke.cmake

foreach(variable CALC WORK_DIR)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "${variable} is not set")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

# Runs calc with `input` as its standard input and any extra arguments after the first
# three. Fails unless the exit code is `expected_exit_code`. Stores stdout and stderr.
function(run_calc input expected_exit_code output_variable)
    file(WRITE "${WORK_DIR}/input.txt" "${input}")
    execute_process(
        COMMAND "${CALC}" ${ARGN}
        INPUT_FILE "${WORK_DIR}/input.txt"
        OUTPUT_VARIABLE output
        ERROR_VARIABLE errors
        RESULT_VARIABLE exit_code
        TIMEOUT 30)
    if(NOT exit_code STREQUAL "${expected_exit_code}")
        message(FATAL_ERROR
            "calc ${ARGN} exited with '${exit_code}', expected ${expected_exit_code}\n"
            "stdout:\n${output}\nstderr:\n${errors}")
    endif()
    set(${output_variable} "${output}${errors}" PARENT_SCOPE)
endfunction()

# Fails unless `text` contains `part`. Plain text, not a regular expression.
function(expect_contains text part)
    string(FIND "${text}" "${part}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Expected to find:\n${part}\nin:\n${text}")
    endif()
endfunction()

# 1. Results, errors, and results after errors.
run_calc("1+2*3\n(1+2)*3\n1+2 junk\n1/0\n2*(3+4)\n:quit\n" 0 out)
expect_contains("${out}" "= 7\n")
expect_contains("${out}" "= 9\n")
expect_contains("${out}" "Error: Unexpected text 'junk'")
expect_contains("${out}" "Error: Division by zero")
expect_contains("${out}" "= 14\n")

# 2. Command-line options.
run_calc("" 0 out --help)
expect_contains("${out}" "Usage: calc")
run_calc("" 2 out --no-such-option)
expect_contains("${out}" "unknown option '--no-such-option'")

message(STATUS "cli_smoke passed")

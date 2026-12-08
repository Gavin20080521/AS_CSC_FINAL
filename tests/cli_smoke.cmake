# Runs the real calc program with piped input and checks what it prints and what it saves.
# CTest calls it as: cmake -DCALC=<program> -DWORK_DIR=<scratch directory> -P cli_smoke.cmake
# The program runs inside WORK_DIR, which is also its HOME, and XDG_DATA_HOME is not set. So
# its default session file is WORK_DIR/.local/share/calc/session.txt, never your own.

foreach(variable CALC WORK_DIR)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "${variable} is not set")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

# The environment calc runs in: cmake -E env sets HOME and removes XDG_DATA_HOME. A check
# that needs another environment changes this list, and sets it back afterwards.
set(default_environment "HOME=${WORK_DIR}" --unset=XDG_DATA_HOME)
set(environment ${default_environment})

# Runs calc with `input` as its standard input and any extra arguments after the first
# three. Fails unless the exit code is `expected_exit_code`. Stores stdout and stderr.
function(run_calc input expected_exit_code output_variable)
    file(WRITE "${WORK_DIR}/input.txt" "${input}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env ${environment} "${CALC}" ${ARGN}
        INPUT_FILE "${WORK_DIR}/input.txt"
        WORKING_DIRECTORY "${WORK_DIR}"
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

# Fails unless `text` contains `part`. Plain text, not a regular expression. As with
# expect_file below, a third argument is a mistake: CMake does not join two quoted strings.
function(expect_contains text part)
    if(ARGC GREATER 2)
        message(FATAL_ERROR "expect_contains takes 2 arguments, got ${ARGC}")
    endif()
    string(FIND "${text}" "${part}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Expected to find:\n${part}\nin:\n${text}")
    endif()
endfunction()

# Fails unless the file at `path` contains exactly `expected`. CMake does not join two
# quoted strings into one, so a third argument is a mistake in this script.
function(expect_file path expected)
    if(ARGC GREATER 2)
        message(FATAL_ERROR "expect_file takes 2 arguments, got ${ARGC}")
    endif()
    file(READ "${path}" actual)
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR "${path} contains:\n${actual}\nexpected:\n${expected}")
    endif()
endfunction()

# 1. Results, errors, and results after errors. The default session file is in HOME, which
# messages write as ~; its folder did not exist and is created.
run_calc("1+2*3\n(1+2)*3\n1+2 junk\n1/0\n2*(3+4)\n:quit\n" 0 out)
expect_contains("${out}" "Calculations will be saved in '~/.local/share/calc/session.txt'.\n")
expect_contains("${out}" "= 7\n")
expect_contains("${out}" "= 9\n")
expect_contains("${out}" "Error: Unexpected text 'junk'")
expect_contains("${out}" "Error: Division by zero")
expect_contains("${out}" "= 14\n")

# 2. Only the successful calculations were saved, and a restart restores them. Each entry
# line ends with a tab and its checksum.
string(CONCAT saved
    "calc-session 2\n"
    "entry\t7\t1+2*3\t742e6575\n"
    "entry\t9\t(1+2)*3\t8fd75cdc\n"
    "entry\t14\t2*(3+4)\t47ec36eb\n"
    "end 3\n")
expect_file("${WORK_DIR}/.local/share/calc/session.txt" "${saved}")
run_calc(":history\n" 0 out)
expect_contains("${out}" "Restored 3 calculations from '~/.local/share/calc/session.txt'")
expect_contains("${out}" "  1. 1+2*3 = 7\n  2. (1+2)*3 = 9\n  3. 2*(3+4) = 14\n")
if(EXISTS "${WORK_DIR}/calc-session.txt")
    message(FATAL_ERROR "calc made calc-session.txt in the folder it ran in")
endif()

# 2a. XDG_DATA_HOME, when it is an absolute path, takes the place of ~/.local/share.
set(environment "HOME=${WORK_DIR}" "XDG_DATA_HOME=${WORK_DIR}/xdg")
run_calc("6*7\n" 0 out)
expect_contains("${out}" "Calculations will be saved in '~/xdg/calc/session.txt'.\n")
expect_file("${WORK_DIR}/xdg/calc/session.txt"
    "calc-session 2\nentry\t42\t6*7\t00c47042\nend 1\n")

# 2b. Without HOME there is no default session file: calc stops and says to use --session,
# which still works.
set(environment --unset=HOME --unset=XDG_DATA_HOME)
run_calc("" 2 out)
expect_contains("${out}" "calc: HOME is not set to an absolute path, so there is no default")
expect_contains("${out}" "session file; use --session FILE\n")
run_calc("1+1\n" 0 out --session no-home.txt)
expect_contains("${out}" "Calculations will be saved in 'no-home.txt'.\n")
expect_contains("${out}" "= 2\n")

# 2c. When the folder of the default session file cannot be created (here ~/.local is a
# file), calc says why, then calculates without saving.
file(MAKE_DIRECTORY "${WORK_DIR}/blocked")
file(WRITE "${WORK_DIR}/blocked/.local" "not a folder\n")
set(environment "HOME=${WORK_DIR}/blocked" --unset=XDG_DATA_HOME)
run_calc("1+1\n" 0 out)
expect_contains("${out}" "calc: cannot create the folder '~/.local/share/calc'")
expect_contains("${out}"
    "Warning: cannot get write access to the session file '~/.local/share/calc/session.txt'")
expect_contains("${out}" "= 2\n")
expect_contains("${out}" "Not saved: 1 calculation from this run")
expect_file("${WORK_DIR}/blocked/.local" "not a folder\n")
set(environment ${default_environment})

# 3. A damaged session file is left unchanged; :recover keeps a copy and its good part.
# This one is in the old format, version 1, which is checked by calculating again; after
# :recover, the file is saved in version 2.
set(damaged "calc-session 1\n7\t1+2*3\n8\t(1+2)*3\nend 2\n")
file(WRITE "${WORK_DIR}/damaged.txt" "${damaged}")
run_calc("4*4\n" 0 out --session damaged.txt)
expect_contains("${out}" "cannot be used (line 3: the result does not match the expression)")
expect_contains("${out}" "= 16\n")
expect_contains("${out}" "Not saved: 1 calculation from this run")
expect_file("${WORK_DIR}/damaged.txt" "${damaged}")

run_calc("5*5\n:recover\n" 0 out --session damaged.txt)
expect_contains("${out}" "The damaged file is now 'damaged.txt.damaged-1'")
expect_file("${WORK_DIR}/damaged.txt.damaged-1" "${damaged}")
expect_file("${WORK_DIR}/damaged.txt"
    "calc-session 2\nentry\t7\t1+2*3\t742e6575\nentry\t25\t5*5\t88f5903a\nend 2\n")
run_calc(":history\n" 0 out --session damaged.txt)
expect_contains("${out}" "Restored 2 calculations from 'damaged.txt'")
expect_contains("${out}" "  1. 1+2*3 = 7\n  2. 5*5 = 25\n")

# 4. A folder given as the session file is never renamed, written to or locked.
file(MAKE_DIRECTORY "${WORK_DIR}/a-folder")
file(WRITE "${WORK_DIR}/a-folder/inside.txt" "keep me\n")
run_calc("1+1\n:reset\n" 0 out --session a-folder)
expect_contains("${out}" "Warning: 'a-folder' is a folder, not a regular file")
expect_contains("${out}" "= 2\n")
expect_contains("${out}" "Error: :reset cannot be used")
expect_file("${WORK_DIR}/a-folder/inside.txt" "keep me\n")
foreach(unexpected a-folder.damaged-1 a-folder.lock)
    if(EXISTS "${WORK_DIR}/${unexpected}")
        message(FATAL_ERROR "calc made '${unexpected}' next to the folder a-folder")
    endif()
endforeach()

# 5. Command-line options.
run_calc("" 0 out --help)
expect_contains("${out}" "Usage: calc")
run_calc("" 2 out --no-such-option)
expect_contains("${out}" "unknown option '--no-such-option'")
run_calc("" 2 out --session)
expect_contains("${out}" "--session needs a file name")

message(STATUS "cli_smoke passed")

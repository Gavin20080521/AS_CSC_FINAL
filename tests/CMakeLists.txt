include(FetchContent)

# Catch2 is downloaded on the first configure, pinned to one release and checked against
# its SHA-256. SYSTEM keeps Catch2's own headers out of our warning checks.
FetchContent_Declare(
    Catch2
    URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.16.1.tar.gz
    URL_HASH SHA256=d16bd1b8b2364918bd472cb216394acb93bde6784890df0d91bccfb3f28d777d
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM
)
FetchContent_MakeAvailable(Catch2)

add_executable(calc_tests
    borrowed_tests.cpp
    bounds_tests.cpp
    completion_tests.cpp
    complex_tests.cpp
    copying_tests.cpp
    display_tests.cpp
    distribution_tests.cpp
    editor_tests.cpp
    expr_tests.cpp
    fit_tests.cpp
    fraction_tests.cpp
    functions_tests.cpp
    graph_tests.cpp
    guarded_tests.cpp
    heading_tests.cpp
    integral_tests.cpp
    line_editor_tests.cpp
    list_tests.cpp
    near_tests.cpp
    pasted_tests.cpp
    problem_tests.cpp
    random_tests.cpp
    repl_tests.cpp
    session_path_tests.cpp
    session_tests.cpp
    sheet_complex_tests.cpp
    sheet_fit_tests.cpp
    sheet_matrix_tests.cpp
    sheet_point_tests.cpp
    sheet_system_tests.cpp
    sheet_table_tests.cpp
    sheet_tests.cpp
    special_tests.cpp
    summary_tests.cpp
    table_tests.cpp
    trig_tests.cpp
    typing_tests.cpp
)
target_link_libraries(calc_tests PRIVATE
    calc_repl calc_session calc_sheet calc_stats calc_graph calc_expr Catch2::Catch2WithMain)
# For wide_functions.hpp, which only calc_stats uses, and complex_math.hpp, which only calc_sheet uses
target_include_directories(calc_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/libs/stats/src ${PROJECT_SOURCE_DIR}/libs/sheet/src)
calc_enable_warnings(calc_tests)

# The Catch2 program is nine CTest tests, which can run at the same time (ctest --parallel 8). Divide
# a part that takes more than about 40 seconds with the preset ubsan on a Mac: AddressSanitizer on
# GitHub takes 3 times as long, on a slow computer there 7 times, and CTest ends a test after 600
# seconds. On failure CTest shows Catch2's report of each failed check. (Catch2's
# catch_discover_tests would run the program during the build to list its test cases, with no time
# limit; on this Mac an AddressSanitizer build of the program did not finish, which would hang the
# build. See docs/04-first-loop.md.)
add_test(NAME unit_tests.equations COMMAND calc_tests "Equation: *")
add_test(NAME unit_tests.integrals COMMAND calc_tests "Integral: *")
add_test(NAME unit_tests.keys COMMAND calc_tests "Typed: any keys*")
add_test(NAME unit_tests.typing
    COMMAND calc_tests "Typed: *" "~Typed: any keys*,Completion: *")  # the comma means "or"
add_test(NAME unit_tests.fits COMMAND calc_tests "Fit*")
add_test(NAME unit_tests.tables COMMAND calc_tests "Table: *")
add_test(NAME unit_tests.systems COMMAND calc_tests "Equation in y: *,System: *,Matrix: *")
add_test(NAME unit_tests.sheets COMMAND calc_tests "Sheet: *")
add_test(NAME unit_tests.others
    COMMAND calc_tests "~Equation: *" "~Integral: *" "~Typed: *" "~Completion: *" "~Fit*"
        "~Table: *" "~Equation in y: *" "~System: *" "~Matrix: *" "~Sheet: *")

# Two calc programs on one session file at the same time, as in two terminal windows.
# POSIX only: it keeps one program running with popen() while the other one runs.
add_executable(two_programs_test two_programs.cpp)
calc_enable_warnings(two_programs_test)
add_dependencies(two_programs_test calc)
add_test(NAME two_programs
    COMMAND two_programs_test $<TARGET_FILE:calc> ${CMAKE_CURRENT_BINARY_DIR}/two_programs)

# Line editing in the real calc program (U4.1 to U4.6): runs it in a pseudo-terminal,
# presses keys and checks what the screen shows. POSIX only.
add_executable(line_editing_test line_editing_test.cpp)
target_link_libraries(line_editing_test PRIVATE calc_repl)
calc_enable_warnings(line_editing_test)
add_dependencies(line_editing_test calc)
add_test(NAME line_editing
    COMMAND line_editing_test $<TARGET_FILE:calc> ${CMAKE_CURRENT_BINARY_DIR}/line_editing)
set_tests_properties(line_editing PROPERTIES TIMEOUT 60)

# Runs the real calc program with piped input and checks what it prints.
add_test(NAME cli_smoke
    COMMAND ${CMAKE_COMMAND}
        -DCALC=$<TARGET_FILE:calc>
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/cli_smoke
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_smoke.cmake)

# Transcript tests (docs/tests.md): each file in transcripts/ shows commands and what a
# terminal prints for them. transcript_test runs the commands in an empty folder and checks
# that they print exactly that. A new file in transcripts/ is picked up by the next build.
# The names have a '.', not a ':', because CMake 4.5 warns about each test with a ':' in it.
add_executable(transcript_test transcript_test.cpp)
calc_enable_warnings(transcript_test)
add_dependencies(transcript_test calc)
file(GLOB transcripts CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/transcripts/*.txt)
foreach(transcript IN LISTS transcripts)
    cmake_path(GET transcript STEM LAST_ONLY name)
    add_test(NAME transcript.${name}
        COMMAND transcript_test $<TARGET_FILE:calc> ${transcript}
            ${CMAKE_CURRENT_BINARY_DIR}/transcripts/${name})
    set_tests_properties(transcript.${name} PROPERTIES TIMEOUT 60)
endforeach()

# The Mac app's own check (apps/mac/Sources/SelfTest.swift): its window, never shown, worked with
# key, mouse and scroll events. It mostly waits for the window, so it is nine tests, each with a
# ninth of its parts, which can run at the same time. OS_ACTIVITY_DT_MODE makes the app print its
# system log here too, so that SwiftUI's warnings about the window fail the test.
if(TARGET calc_app)
    foreach(share RANGE 1 9)
        add_test(NAME mac_app.${share} COMMAND ${CALC_APP_EXECUTABLE} --self-test ${share}/9)
        set_tests_properties(mac_app.${share} PROPERTIES
            TIMEOUT 120
            ENVIRONMENT OS_ACTIVITY_DT_MODE=YES
            FAIL_REGULAR_EXPRESSION
                "[Cc]ycle detected|Publishing changes from within view updates|Modifying state during view update")
    endforeach()
endif()

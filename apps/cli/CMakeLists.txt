# calc_repl: the read-evaluate-print loop as a library, so tests can drive it with
# string streams. calc: the executable, which only handles command-line options.
add_library(calc_repl STATIC repl.cpp)
target_include_directories(calc_repl PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(calc_repl PUBLIC calc_session calc_expr)
calc_enable_warnings(calc_repl)

add_executable(calc main.cpp)
target_link_libraries(calc PRIVATE calc_repl)
calc_enable_warnings(calc)

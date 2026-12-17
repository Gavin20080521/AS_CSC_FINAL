# calc_repl: the read-evaluate-print loop as a library, so tests can drive it with
# string streams; the commands for tables and graphs (table_command.cpp, graph_command.cpp, and
# command_parts.cpp, which both use); the page that shows graphs (graph_page.cpp) and how it is
# opened (open_file.cpp, POSIX); where the session file is by default (session_path.cpp); and
# line editing in a terminal (line_editor.cpp works on bytes only, terminal.cpp is the POSIX
# part).
# calc: the executable, which only handles command-line options and the environment.
add_library(calc_repl STATIC
    command_parts.cpp
    graph_command.cpp
    graph_page.cpp
    line_editor.cpp
    open_file.cpp
    repl.cpp
    session_path.cpp
    table_command.cpp
    terminal.cpp
)
target_include_directories(calc_repl PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(calc_repl PUBLIC calc_session calc_graph calc_expr)
calc_enable_warnings(calc_repl)

add_executable(calc main.cpp)
target_link_libraries(calc PRIVATE calc_repl)
calc_enable_warnings(calc)

# `cmake --install build/release --prefix ~/.local` copies calc to ~/.local/bin (README).
# calc is the only thing installed.
install(TARGETS calc RUNTIME DESTINATION bin)

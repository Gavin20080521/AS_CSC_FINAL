# calc_session: the history of one session, its save file, the lock that lets only one
# program write that file, and recovery from a damaged save file. Depends on calc_expr,
# which evaluates the calculations (and checks the calculations in a version 1 save file), and
# on calc_graph, for the window of graphs, which is saved too. whole_file.cpp writes a file in one
# step. The lock needs POSIX (macOS, Linux).
add_library(calc_session STATIC
    src/crc32.cpp
    src/file_lock.cpp
    src/session.cpp
    src/session_file.cpp
    src/whole_file.cpp
)
target_include_directories(calc_session PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(calc_session PUBLIC calc_graph calc_expr)
calc_enable_warnings(calc_session)

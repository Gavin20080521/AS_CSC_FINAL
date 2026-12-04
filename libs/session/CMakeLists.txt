# calc_session: the history of one session, its save file, the lock that lets only one
# program write that file, and recovery from a damaged save file. Depends on calc_expr,
# which it uses to check the saved calculations. The lock needs POSIX (macOS, Linux).
add_library(calc_session STATIC
    src/file_lock.cpp
    src/session.cpp
    src/session_file.cpp
)
target_include_directories(calc_session PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(calc_session PUBLIC calc_expr)
calc_enable_warnings(calc_session)

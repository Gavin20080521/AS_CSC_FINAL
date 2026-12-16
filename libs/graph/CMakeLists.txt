# calc_graph: the functions Y1 to Y9 and Y0 at many values of x (step 16): the x values of a
# table (x_values.cpp) and the table itself (table.cpp). It only calculates; apps/cli reads the
# command and prints. Graphs (step 17) will use the same library. Depends on calc_expr, which
# calculates the functions.
add_library(calc_graph STATIC
    src/table.cpp
    src/x_values.cpp
)
target_include_directories(calc_graph PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(calc_graph PUBLIC calc_expr)
calc_enable_warnings(calc_graph)

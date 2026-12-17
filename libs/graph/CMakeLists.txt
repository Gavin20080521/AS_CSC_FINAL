# calc_graph: the functions Y1 to Y9 and Y0 at many values of x. Tables (step 16): the x values
# (x_values.cpp) and the table itself (table.cpp). Graphs (step 17): the window (window.cpp), the
# curves in it (graph.cpp), and the graph as an SVG picture (svg.cpp). It only calculates and
# makes text; apps/cli reads the commands, prints and writes the files. Depends on calc_expr,
# which calculates the functions.
add_library(calc_graph STATIC
    src/graph.cpp
    src/svg.cpp
    src/table.cpp
    src/window.cpp
    src/x_values.cpp
)
target_include_directories(calc_graph PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(calc_graph PUBLIC calc_expr)
calc_enable_warnings(calc_graph)

# calc_sheet: a sheet of lines, as the Mac app shows it (docs/07-mac-app.md, section 3). How a line
# is read (tokens.cpp, reader.cpp), what it is worth (evaluator.cpp), how a textbook would set it
# (formula.cpp), exact results such as 3√2 (exact.cpp), where its curve goes (curve.cpp),
# derivatives (derivative.cpp), the points that a graph marks (points.cpp), equations
# (equation.cpp), integrals (integral.cpp), and the sheet itself, whose lines can use each other's
# names (sheet.cpp). For integrals, places.cpp says where to look closely, and near.cpp calculates
# values there with all their digits.
# c_interface/ is the same for Swift, which can call C but not this C++.
# Depends on calc_expr for the arithmetic, so the app and the terminal program give the same results.
add_library(calc_sheet STATIC
    src/c_interface.cpp
    src/curve.cpp
    src/derivative.cpp
    src/equation.cpp
    src/evaluator.cpp
    src/exact.cpp
    src/expression.cpp
    src/formula.cpp
    src/integral.cpp
    src/near.cpp
    src/places.cpp
    src/points.cpp
    src/reader.cpp
    src/sheet.cpp
    src/tokens.cpp
)
target_include_directories(calc_sheet PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/c_interface)
target_link_libraries(calc_sheet PUBLIC calc_expr)
calc_enable_warnings(calc_sheet)

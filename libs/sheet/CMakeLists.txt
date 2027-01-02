# calc_sheet: a sheet of lines, as the Mac app shows it (docs/07-mac-app.md, section 3). How a line
# is read (tokens.cpp, symbols.cpp, reader.cpp), what it is worth (evaluator.cpp), how a textbook
# would set it (formula.cpp), exact results such as 3√2 (exact.cpp), where its curve goes (curve.cpp),
# derivatives (derivative.cpp) and the y of 2x + y = 5 (solved_for.cpp), both as simple as a textbook
# writes them (simplify.cpp), the points that a graph marks (points.cpp), equations
# (equation.cpp, with zeros_beside.cpp for solutions that are very small, very large or right next
# to a pole, bounds.cpp for where there can be none, and identity.cpp for equations that are true
# for every x), integrals (integral.cpp), and the sheet itself, whose lines can use each other's
# names (sheet.cpp), with what to type on a new line for the derivative or the integral of a curve
# (next_line.cpp). For equations and integrals, places.cpp says where to look closely, and near.cpp
# calculates values there with all their digits. For angles that were most likely meant in degrees,
# or in radians, angles.cpp finds them in a line. A line that is typed is seen as in a textbook too,
# with the cursor in it: how a text is seen (typed.cpp), its text again (typed_text.cpp), what each
# key does (editor.cpp), and the names that the letters before the cursor can become
# (completion.cpp). Lines that are points, such as (2, 3) (pairs.cpp). Tables between the lines:
# their columns and cells (table.cpp), what is written at the top of a column (heading.cpp), and
# what is pasted from a spreadsheet (pasted.cpp). Lines that fit a formula to a table, such as
# v = u + a t: which lines those are (fit_line.cpp) and what they can call its columns
# (table_names.cpp), what their letters are (fit_letters.cpp), and the curve (fit_curve.cpp).
# Counting and probability: 5!, nCr, P( ) and the functions of a TI-84 (special.cpp), where a P( )
# and its X are in a line (probability.cpp), lines such as X ~ N(100, 15) (random_line.cpp), and the
# a of P(X < a) = 0.95 (conditions.cpp). Lists such as [3, 5, 8], and what their numbers have in
# common, such as the mean (lists.cpp); which columns of tables are the lists in a line
# (list_names.cpp); and the lines stats(v), histogram(v, 5) and boxplot(v) (statistics.cpp).
# Complex numbers such as 3 + 4i: how to calculate with them (complex_math.cpp), what a line with
# them is worth (complex_evaluator.cpp), and all roots of a polynomial (complex_roots.cpp). Why a
# line has no value, real or not, is said by failure.cpp. Systems of equations such as
# 2x + y = 5, x - y = 1: which lines those are, one equation below the other (system_text.cpp); each
# equation as numbers times its unknowns (linear_form.cpp); and the solution (equation_system.cpp),
# by elimination (elimination.cpp) with fractions, as long as they are not too long (quantity.cpp).
# Matrices such as [2, 1; 1, -1] are calculated with the same fractions (matrices.cpp).
# What a line gives to homework in another program: text, rounded numbers, LaTeX and MathML
# (copied.cpp, markup.cpp); and which lines one sheet takes over from another one, so that it has
# the names that it uses (borrowed.cpp).
# c_interface/ is the same for Swift, which can call C but not this C++. A mistake in Calc that ends
# with an exception must not end the app (guarded.cpp).
# Depends on calc_expr for the arithmetic, and on calc_graph for the numbers from 0 in steps of 0.1,
# so the app and the terminal program give the same results; and on calc_stats for fits,
# distributions and what numbers have in common.
add_library(calc_sheet STATIC
    src/angles.cpp
    src/borrowed.cpp
    src/bounds.cpp
    src/c_interface.cpp
    src/completion.cpp
    src/complex_evaluator.cpp
    src/complex_math.cpp
    src/complex_roots.cpp
    src/conditions.cpp
    src/copied.cpp
    src/curve.cpp
    src/derivative.cpp
    src/editor.cpp
    src/elimination.cpp
    src/equation.cpp
    src/equation_system.cpp
    src/evaluator.cpp
    src/exact.cpp
    src/expression.cpp
    src/failure.cpp
    src/fit_curve.cpp
    src/fit_letters.cpp
    src/fit_line.cpp
    src/formula.cpp
    src/guarded.cpp
    src/heading.cpp
    src/identity.cpp
    src/integral.cpp
    src/linear_form.cpp
    src/list_names.cpp
    src/lists.cpp
    src/markup.cpp
    src/matrices.cpp
    src/names.cpp
    src/near.cpp
    src/next_line.cpp
    src/pairs.cpp
    src/pasted.cpp
    src/places.cpp
    src/points.cpp
    src/probability.cpp
    src/quantity.cpp
    src/random_line.cpp
    src/reader.cpp
    src/sheet.cpp
    src/simplify.cpp
    src/solved_for.cpp
    src/special.cpp
    src/statistics.cpp
    src/symbols.cpp
    src/system_text.cpp
    src/table.cpp
    src/table_names.cpp
    src/tokens.cpp
    src/typed.cpp
    src/typed_formula.cpp
    src/typed_text.cpp
    src/zeros_beside.cpp
)
target_include_directories(calc_sheet PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/c_interface)
target_link_libraries(calc_sheet PUBLIC calc_expr calc_stats PRIVATE calc_graph)
calc_enable_warnings(calc_sheet)

# calc_expr: lexer, parser, syntax tree, evaluator, the arithmetic that the evaluator does with
# numbers (arithmetic.cpp; the Mac app uses it too), the built-in functions and constants
# (trig.cpp: sin, cos, tan and their inverses in radians or degrees), Ans in front of a line
# that starts with an operator (ans.cpp), the names that variables can have (variables.cpp),
# the functions Y1 to Y9 and Y0 that the user defines (functions.cpp), exact number <-> text
# conversions (number.cpp), how results are shown in each display mode (display.cpp), and as
# fractions for >Frac (fraction.cpp).
# Depends only on the C++ standard library.
add_library(calc_expr STATIC
    src/ans.cpp
    src/arithmetic.cpp
    src/ast.cpp
    src/builtins.cpp
    src/decimal.cpp
    src/display.cpp
    src/evaluator.cpp
    src/fraction.cpp
    src/functions.cpp
    src/lexer.cpp
    src/number.cpp
    src/parentheses.cpp
    src/parser.cpp
    src/trig.cpp
    src/utf8.cpp
    src/variables.cpp
)
target_include_directories(calc_expr PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(calc_expr PUBLIC cxx_std_23)
calc_enable_warnings(calc_expr)

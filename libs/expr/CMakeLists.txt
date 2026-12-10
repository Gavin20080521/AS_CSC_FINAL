# calc_expr: lexer, parser, syntax tree, evaluator, the built-in functions and constants, and
# number <-> text conversions.
# Depends only on the C++ standard library.
add_library(calc_expr STATIC
    src/ast.cpp
    src/builtins.cpp
    src/decimal.cpp
    src/evaluator.cpp
    src/lexer.cpp
    src/number.cpp
    src/parser.cpp
)
target_include_directories(calc_expr PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(calc_expr PUBLIC cxx_std_23)
calc_enable_warnings(calc_expr)

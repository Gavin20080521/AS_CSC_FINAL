# calc_stats: finds the numbers with which a formula fits points best (fit.cpp), such as the m and
# the b of m x + b, or the numbers of a e^(k x) + c. The formula comes as steps (model.cpp). The
# search (search.cpp) takes its starting values from the points, tries many, and goes downhill from
# the best (squares.cpp). The last steps have 30 digits (last_steps.cpp, wide_functions.hpp).
# result.cpp says whether the numbers that were found mean anything, interchangeable.cpp whether the
# formula has more of them than it needs, and nicest.cpp takes the positive ones if others are as
# good. Step 22 of the Mac app uses it (docs/07-mac-app.md, section 3).
# For step 23, the normal, binomial and seven other distributions: their probabilities, with all
# their digits also where they are very small, and back from a probability to x (distribution.cpp),
# from the gamma and beta functions (gamma_beta.cpp). And what a list of numbers has: its mean,
# standard deviation and quartiles, with the bars of its histogram and its box plot (summary.cpp).
# Depends on calc_expr for the numbers with 30 digits (wide.hpp).
add_library(calc_stats STATIC
    src/centered.cpp
    src/distribution.cpp
    src/fit.cpp
    src/gamma_beta.cpp
    src/interchangeable.cpp
    src/last_steps.cpp
    src/model.cpp
    src/nicest.cpp
    src/result.cpp
    src/search.cpp
    src/squares.cpp
    src/summary.cpp
)
target_include_directories(calc_stats PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(calc_stats PRIVATE calc_expr)
target_compile_features(calc_stats PUBLIC cxx_std_23)
# A fit calculates the formula thousands of times, which would take 10 times as long in a debug
# build.
if(NOT MSVC)
    target_compile_options(calc_stats PRIVATE $<$<CONFIG:Debug>:-O2>)
endif()
calc_enable_warnings(calc_stats)

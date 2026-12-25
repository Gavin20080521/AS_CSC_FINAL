# calc_stats: the line that fits points best (linear_fit.cpp). Step 22 of the Mac app is going to use
# it (docs/07-mac-app.md, section 2); until then only its tests do.
# Depends only on the C++ standard library.
add_library(calc_stats STATIC
    src/linear_fit.cpp
)
target_include_directories(calc_stats PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(calc_stats PUBLIC cxx_std_23)
calc_enable_warnings(calc_stats)

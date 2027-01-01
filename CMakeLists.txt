cmake_minimum_required(VERSION 3.25)

# On a Mac, everything is built for macOS 14 and later: the Mac app (apps/mac) needs 14, and the
# C++ libraries it links must not need a newer macOS than the app. CMake asks for this before
# project(). A value given with -D or in the MACOSX_DEPLOYMENT_TARGET environment variable is kept.
if(CMAKE_HOST_APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET
   AND NOT DEFINED ENV{MACOSX_DEPLOYMENT_TARGET})
    set(CMAKE_OSX_DEPLOYMENT_TARGET 14.0 CACHE STRING "Oldest macOS that the programs run on" FORCE)
endif()

project(calc
    VERSION 0.1.0
    DESCRIPTION "Scientific calculator for the command line"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# In debug builds on a Mac, the standard library checks how it is used, as that of GCC 15 does:
# reading the first number of an empty vector ends the program with a message, instead of going on
# with whatever is in memory there.
add_compile_definitions($<$<CONFIG:Debug>:_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG>)
# compile_commands.json lets clangd understand the project.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(CALC_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

# Warning flags for the project's own targets only (third-party code such as Catch2 is not
# affected). Never add -ffast-math: it silently breaks NaN checks (docs/01-requirements.md).
function(calc_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
        if(CALC_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion)
        if(CALC_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

add_subdirectory(libs/expr)
add_subdirectory(libs/graph)
add_subdirectory(libs/session)
add_subdirectory(libs/sheet)
add_subdirectory(libs/stats)
add_subdirectory(apps/cli)

# The Mac app is built with Swift, which a sanitizer build of the libraries could not link without
# the same sanitizer; so it is off for those builds (the ubsan and asan presets).
if(APPLE AND NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize")
    set(calc_app_default ON)
else()
    set(calc_app_default OFF)
endif()
option(CALC_BUILD_APP "Build Calc.app, the Mac app (macOS, with Xcode or the Command Line Tools)"
    ${calc_app_default})
if(CALC_BUILD_APP)
    add_subdirectory(apps/mac)
endif()

# The tests download Catch2 on the first configure. Configure with -DBUILD_TESTING=OFF to
# build only the program, without network access.
option(BUILD_TESTING "Build the tests" ON)
if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()

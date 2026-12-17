cmake_minimum_required(VERSION 3.25)

project(calc
    VERSION 0.1.0
    DESCRIPTION "Scientific calculator for the command line"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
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
add_subdirectory(apps/cli)

# The tests download Catch2 on the first configure. Configure with -DBUILD_TESTING=OFF to
# build only the program, without network access.
option(BUILD_TESTING "Build the tests" ON)
if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()

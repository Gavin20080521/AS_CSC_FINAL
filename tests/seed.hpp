#pragma once

#include <cstdint>
#include <cstdlib>

// The seed of a test with random lines or numbers. It is the same each time, but others can be
// tried, and each of them has to pass:
//     CALC_TEST_SEED=5 build/debug/tests/calc_tests "Typed: any keys in any order"
inline std::uint32_t test_seed(std::uint32_t usual) {
    const char* const other = std::getenv("CALC_TEST_SEED");
    return usual + (other == nullptr ? 0U : static_cast<std::uint32_t>(std::atoi(other)));
}

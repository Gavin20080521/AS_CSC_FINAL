#pragma once

// For the tests of the Mac app's sheet: an expression of x, ready to be calculated, without a
// sheet around it.

#include <catch2/catch_test_macros.hpp>
#include <string_view>

#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/reader.hpp"

// The expression that `text` says. It can use f(x), if `f` says what that is.
inline calc::sheet::Prepared expression_of_x(std::string_view text, std::string_view f = "") {
    calc::sheet::Names names;
    calc::sheet::Values values;
    if (!f.empty()) {
        names.functions.insert("f");
        values.functions["f"] = expression_of_x(f);
    }
    const auto tokens = calc::sheet::tokenize(text);
    const auto expression = calc::sheet::read_expression(tokens.tokens, names);
    REQUIRE(expression.has_value());
    return calc::sheet::prepare(**expression, values);
}

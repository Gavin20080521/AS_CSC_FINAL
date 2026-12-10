// Tests for calc_expr: rules R1-R9, S1-S5 and N1-N8 in docs/01-requirements.md, section 3.

#include <catch2/catch_test_macros.hpp>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "calc/expr/ast.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/evaluator.hpp"
#include "calc/expr/limits.hpp"
#include "calc/expr/number.hpp"
#include "calc/expr/parser.hpp"

using namespace calc::expr;

namespace {

double value_of(std::string_view text) {
    const Result<double> result = evaluate_text(text);
    INFO("input: " << text);
    if (!result) FAIL("unexpected error: " << result.error().message);
    return *result;
}

Error error_of(std::string_view text) {
    const Result<double> result = evaluate_text(text);
    INFO("input: " << text);
    if (result) FAIL("expected an error, got " << *result);
    return result.error();
}

// The fully parenthesized form of the parsed input, e.g. "(1 + (2 * 3))".
std::string tree_of(std::string_view text) {
    const Result<NodePtr> tree = parse(text);
    INFO("input: " << text);
    if (!tree) FAIL("unexpected error: " << tree.error().message);
    return to_string(**tree);
}

void check_error(std::string_view text, ErrorKind kind, std::string_view message, std::size_t begin,
                 std::size_t end) {
    const Error error = error_of(text);
    INFO("input: " << text);
    CHECK(error.kind == kind);
    CHECK(error.message == message);
    CHECK(error.span.begin == begin);
    CHECK(error.span.end == end);
}

}  // namespace

TEST_CASE("Acceptance: precedence and parentheses") {
    CHECK(value_of("1+2*3") == 7);
    CHECK(value_of("(1+2)*3") == 9);
}

TEST_CASE("* and / bind tighter than + and -, and all four are left-associative (S1)") {
    CHECK(tree_of("1+2*3") == "(1 + (2 * 3))");
    CHECK(tree_of("1*2+3") == "((1 * 2) + 3)");
    CHECK(tree_of("1-2-3") == "((1 - 2) - 3)");
    CHECK(tree_of("1-2+3") == "((1 - 2) + 3)");
    CHECK(tree_of("8/4/2") == "((8 / 4) / 2)");
    CHECK(tree_of("(1+2)*3") == "((1 + 2) * 3)");
    CHECK(value_of("1-2-3") == -4);
    CHECK(value_of("8/4/2") == 1);
    CHECK(value_of("2*(3+4)-5/2") == 11.5);
}

TEST_CASE("Unary minus (S2)") {
    CHECK(tree_of("-2*3") == "((-2) * 3)");
    CHECK(tree_of("2*-3") == "(2 * (-3))");
    CHECK(tree_of("--2") == "(-(-2))");
    CHECK(tree_of("1--2") == "(1 - (-2))");
    CHECK(tree_of("-(1+2)") == "(-(1 + 2))");
    CHECK(value_of("--2") == 2);
    CHECK(value_of("1--2") == 3);
    CHECK(value_of("-(1+2)*2") == -6);
}

TEST_CASE("A result is never -0 (N6)") {
    CHECK_FALSE(std::signbit(value_of("-0")));
    CHECK_FALSE(std::signbit(value_of("0*-1")));
    CHECK_FALSE(std::signbit(value_of("-0/5")));
}

TEST_CASE("Number literals (R2, R3)") {
    CHECK(value_of("12") == 12);
    CHECK(value_of("1.5") == 1.5);
    CHECK(value_of("1.") == 1);
    CHECK(value_of(".5") == 0.5);
    CHECK(value_of("1e3") == 1000);
    CHECK(value_of("1E3") == 1000);
    CHECK(value_of("1e+3") == 1000);
    CHECK(value_of("2.5e-3") == 2.5e-3);
    CHECK(value_of("1.e2") == 100);
    CHECK(value_of(" \t1 +\t2 ") == 3);
    check_error("1+.", ErrorKind::Syntax, "A number cannot be just '.'", 2, 3);
}

TEST_CASE("An e right after a number always starts an exponent (R4)") {
    for (const char* text : {"1e", "2e", "1E", "1e+", "2e-", "2e-x", "2ex", "3e*2", "1+2e"}) {
        const Error error = error_of(text);
        INFO("input: " << text);
        CHECK(error.kind == ErrorKind::Syntax);
        CHECK(error.message.starts_with("Incomplete exponent"));
    }
    check_error("2e-x", ErrorKind::Syntax,
                "Incomplete exponent in '2e-': write digits after the e, as in 2e5", 0, 3);
}

TEST_CASE("Malformed numbers (R5)") {
    check_error("1.2.3", ErrorKind::Syntax, "Malformed number '1.2.3'", 0, 5);
    check_error("1e5.5", ErrorKind::Syntax, "Malformed number '1e5.5'", 0, 5);
    check_error("1 000", ErrorKind::Syntax,
                "Missing an operator before '000' (write * to multiply)", 2, 5);
}

TEST_CASE("The whole input must be one expression (S3, R9)") {
    check_error("1+2 junk", ErrorKind::Syntax, "Unexpected text 'junk'", 4, 8);
    check_error("1 2", ErrorKind::Syntax, "Missing an operator before '2' (write * to multiply)", 2,
                3);
    check_error("(1+2)3", ErrorKind::Syntax, "Missing an operator before '3' (write * to multiply)",
                5, 6);
    check_error("2(3+4)", ErrorKind::Syntax, "Missing an operator before '(' (write * to multiply)",
                1, 2);
    check_error("2x", ErrorKind::Syntax, "Unexpected text 'x'", 1, 2);
    check_error("1+2)", ErrorKind::Syntax, "Unmatched ')'", 3, 4);
}

TEST_CASE("Incomplete expressions are rejected (S4, S5)") {
    check_error("", ErrorKind::Syntax, "The input is empty", 0, 0);
    check_error("1+", ErrorKind::Syntax, "The expression is incomplete", 2, 2);
    check_error("-", ErrorKind::Syntax, "The expression is incomplete", 1, 1);
    check_error("(", ErrorKind::Syntax, "The expression is incomplete", 1, 1);
    check_error("(1+2", ErrorKind::Syntax, "Missing ')' to close this '('", 0, 1);
    check_error("((1+2)", ErrorKind::Syntax, "Missing ')' to close this '('", 0, 1);
    check_error("*2", ErrorKind::Syntax, "Missing a number before '*'", 0, 1);
    check_error("()", ErrorKind::Syntax, "Missing a number before ')'", 1, 2);
    check_error("+2", ErrorKind::Syntax,
                "Missing a number before '+' (a leading + is not supported)", 0, 1);
    check_error("1++2", ErrorKind::Syntax,
                "Missing a number before '+' (a leading + is not supported)", 2, 3);
}

TEST_CASE("Characters outside the grammar are rejected (R1)") {
    check_error(
        "2\xC3\x97"
        "3",
        ErrorKind::Syntax, "Only ASCII characters are accepted (use * to multiply and / to divide)",
        1, 3);
    check_error("1$", ErrorKind::Syntax, "Unexpected character '$'", 1, 2);
    check_error("1\x01", ErrorKind::Syntax, "Unexpected control character (code 1)", 1, 2);
}

TEST_CASE("Division by zero is an error, pointing at the divisor (N3)") {
    check_error("1/0", ErrorKind::DivideByZero, "Division by zero", 2, 3);
    check_error("0/0", ErrorKind::DivideByZero, "Division by zero", 2, 3);
    check_error("1/(2-2)", ErrorKind::DivideByZero, "Division by zero", 2, 7);
    check_error("1/-0", ErrorKind::DivideByZero, "Division by zero", 2, 4);
}

TEST_CASE("Overflow is an error (N4)") {
    check_error("1e308*10", ErrorKind::Overflow, "Overflow: the result is too large", 0, 8);
    check_error("1e308+1e308", ErrorKind::Overflow, "Overflow: the result is too large", 0, 11);
    check_error("-1e308*10", ErrorKind::Overflow, "Overflow: the result is too large", 0, 9);
    check_error("2*(1e200*1e200)", ErrorKind::Overflow, "Overflow: the result is too large", 2, 15);
}

TEST_CASE("Numbers that a double cannot hold are rejected (N2)") {
    check_error("1e400", ErrorKind::OutOfRange, "Number is too large: '1e400'", 0, 5);
    check_error("1e-310", ErrorKind::OutOfRange, "Number is too small: '1e-310'", 0, 6);
    check_error("1e-400", ErrorKind::OutOfRange, "Number is too small: '1e-400'", 0, 6);
    CHECK(value_of("0e999") == 0);
    CHECK(value_of("0.000") == 0);
    CHECK(value_of("1.7976931348623157e308") == DBL_MAX);
    CHECK(value_of("2.2250738585072014e-308") == DBL_MIN);
}

TEST_CASE("Results may underflow gradually (N5)") {
    CHECK(value_of("1e-300*1e-300") == 0);
    const double tiny = value_of("1e-300*1e-10");
    CHECK(tiny > 0);
    CHECK(tiny < DBL_MIN);
}

TEST_CASE("^ is right-associative and binds tighter than unary minus (S1, S2)") {
    CHECK(tree_of("2^3^2") == "(2 ^ (3 ^ 2))");
    CHECK(tree_of("(2^3)^2") == "((2 ^ 3) ^ 2)");
    CHECK(tree_of("-2^2") == "(-(2 ^ 2))");
    CHECK(tree_of("2^-3") == "(2 ^ (-3))");
    CHECK(tree_of("(-2)^3") == "((-2) ^ 3)");
    CHECK(tree_of("-2^-2") == "(-(2 ^ (-2)))");
    CHECK(tree_of("2^-3^2") == "(2 ^ (-(3 ^ 2)))");
    CHECK(tree_of("2^3*4") == "((2 ^ 3) * 4)");
    CHECK(tree_of("4*2^3") == "(4 * (2 ^ 3))");
    CHECK(tree_of("1+2^3") == "(1 + (2 ^ 3))");
    CHECK(value_of("2^3^2") == 512);
    CHECK(value_of("(2^3)^2") == 64);
    CHECK(value_of("-2^2") == -4);
    CHECK(value_of("2^-3") == 0.125);
    CHECK(value_of("(-2)^3") == -8);
    CHECK(value_of("-2^-2") == -0.25);
    CHECK(value_of("2^3*4") == 32);
}

TEST_CASE("Mistakes with ^ are syntax errors (S5)") {
    check_error("^2", ErrorKind::Syntax, "Missing a number before '^'", 0, 1);
    check_error("2+^3", ErrorKind::Syntax, "Missing a number before '^'", 2, 3);
    check_error("2^^3", ErrorKind::Syntax, "Missing a number before '^'", 2, 3);
    check_error("2^", ErrorKind::Syntax, "The expression is incomplete", 2, 2);
}

TEST_CASE("A negative base needs a whole-number exponent (N7)") {
    constexpr std::string_view message =
        "A negative number can only be raised to a whole-number power";
    // The error marks the whole power.
    check_error("(-8)^(1/3)", ErrorKind::Domain, message, 0, 10);
    check_error("1+(-2)^0.5", ErrorKind::Domain, message, 2, 10);
    check_error("(-8)^(-1/3)", ErrorKind::Domain, message, 0, 11);
    // Only the exponent's value counts: 2/2 is exactly 1.
    CHECK(value_of("(-8)^(2/2)") == -8);
    CHECK(value_of("(-2)^2") == 4);
    CHECK(value_of("(-2)^-1") == -0.5);
    CHECK(value_of("(-1)^1e300") == 1);  // every double this large is a whole number
}

TEST_CASE("0 to a negative power is a division by zero, and 0^0 is 1 (N8)") {
    check_error("0^-1", ErrorKind::DivideByZero, "Division by zero", 0, 4);
    check_error("(1-1)^-0.5", ErrorKind::DivideByZero, "Division by zero", 0, 10);
    CHECK(value_of("0^0") == 1);
    CHECK(value_of("(1-1)^(2-2)") == 1);
    CHECK(value_of("0^0.5") == 0);
    CHECK(value_of("0^2") == 0);
}

TEST_CASE("Powers overflow and underflow like the other operators (N4, N5, N6)") {
    check_error("10^400", ErrorKind::Overflow, "Overflow: the result is too large", 0, 6);
    check_error("(-10)^401", ErrorKind::Overflow, "Overflow: the result is too large", 0, 9);
    check_error("2^2^2^2^2", ErrorKind::Overflow, "Overflow: the result is too large", 0, 9);
    CHECK(value_of("10^-400") == 0);
    const double tiny = value_of("2^-1074");
    CHECK(tiny > 0);
    CHECK(tiny < DBL_MIN);
    CHECK_FALSE(std::signbit(value_of("(-2)^-1101")));  // -0 becomes 0
}

TEST_CASE("Input length limit") {
    const std::string longest = "1" + std::string(kMaxInputLength - 1, ' ');
    CHECK(value_of(longest) == 1);
    check_error(longest + " ", ErrorKind::Limit,
                "Input is too long: 1001 characters (the limit is 1000)", 1000, 1001);
}

TEST_CASE("Nesting depth limit") {
    const auto nested = [](std::size_t depth) {
        return std::string(depth, '(') + "1" + std::string(depth, ')');
    };
    CHECK(value_of(nested(kMaxNestingDepth)) == 1);
    const Error too_deep = error_of(nested(kMaxNestingDepth + 1));
    CHECK(too_deep.kind == ErrorKind::Limit);
    CHECK(too_deep.span.begin == kMaxNestingDepth);  // the first '(' over the limit

    const auto minuses = [](std::size_t count) { return std::string(count, '-') + "1"; };
    CHECK(value_of(minuses(kMaxNestingDepth)) == 1);
    CHECK(error_of(minuses(kMaxNestingDepth + 1)).kind == ErrorKind::Limit);

    // Far beyond the limit: an error, not a crash. parse() skips the input length check.
    const Result<NodePtr> very_deep = parse(std::string(100000, '('));
    REQUIRE_FALSE(very_deep.has_value());
    CHECK(very_deep.error().kind == ErrorKind::Limit);
}

TEST_CASE("Operator count limit") {
    const auto chain = [](std::size_t operators, std::string_view step) {
        std::string text = "1";
        for (std::size_t i = 0; i < operators; ++i) text += step;
        return text;
    };
    CHECK(value_of(chain(kMaxOperators, "+1")) == 257);
    CHECK(value_of(chain(kMaxOperators / 2, "*2/2")) == 1);
    const Error too_many = error_of(chain(kMaxOperators + 1, "+1"));
    CHECK(too_many.kind == ErrorKind::Limit);
    CHECK(too_many.message == "Too many operators: at most 256 in one expression");

    // ^ is right-associative: each ^ is one more level of recursion in the parser, and the
    // operator limit bounds that depth too.
    CHECK(value_of(chain(kMaxOperators, "^1")) == 1);
    CHECK(error_of(chain(kMaxOperators + 1, "^1")).kind == ErrorKind::Limit);
    // Far beyond the limit: an error, not a crash. parse() skips the input length check.
    const Result<NodePtr> very_long = parse(chain(100000, "^1"));
    REQUIRE_FALSE(very_long.has_value());
    CHECK(very_long.error().kind == ErrorKind::Limit);
}

TEST_CASE("Display format") {
    CHECK(format_for_display(7) == "7");
    CHECK(format_for_display(11.5) == "11.5");
    CHECK(format_for_display(-2.5) == "-2.5");
    CHECK(format_for_display(-0.0) == "0");
    CHECK(format_for_display(0.1 + 0.2) == "0.3");
    CHECK(format_for_display(1.0 / 3) == "0.3333333333");
    CHECK(format_for_display(1234567890) == "1234567890");
    CHECK(format_for_display(12345678901) == "1.23456789e10");
    CHECK(format_for_display(1e20) == "1e20");
    CHECK(format_for_display(1.5e-7) == "1.5e-7");
    CHECK(format_for_display(0.0001) == "0.0001");
    CHECK(format_for_display(0.00001) == "1e-5");
    CHECK(format_for_display(DBL_MAX) == "1.797693135e308");
}

TEST_CASE("Exact format reads back as exactly the same double") {
    const double values[] = {
        0.1 + 0.2,     1.0 / 3, 1e20,    -2.5,   7,
        123456789.125, DBL_MAX, DBL_MIN, 1e-310, std::numeric_limits<double>::denorm_min()};
    for (const double value : values) {
        const std::string text = format_exact(value);
        INFO("text: " << text);
        const std::optional<double> back = parse_exact(text);
        REQUIRE(back.has_value());
        CHECK(*back == value);
    }
    CHECK(format_exact(7) == "7");
    CHECK(format_exact(-0.0) == "0");
}

TEST_CASE("parse_exact accepts only the exact format") {
    for (const char* bad : {"", "-", "+1", "--1", " 1", "1 ", "1e", "1.2.3", ".", "abc", "inf",
                            "nan", "1e400", "0x10", "1,5"}) {
        INFO("text: " << bad);
        CHECK_FALSE(parse_exact(bad).has_value());
    }
    CHECK(parse_exact("1e-04") == 1e-4);
    CHECK(parse_exact("-1.5e+20") == -1.5e20);
    const std::optional<double> zero = parse_exact("-0");
    REQUIRE(zero.has_value());
    CHECK_FALSE(std::signbit(*zero));
}

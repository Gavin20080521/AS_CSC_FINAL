// Tests for calc_expr: rules R1-R11, S1-S9 and N1-N13 in docs/01-requirements.md, section 3.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <format>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/ans.hpp"
#include "calc/expr/ast.hpp"
#include "calc/expr/builtins.hpp"
#include "calc/expr/display.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/evaluator.hpp"
#include "calc/expr/lexer.hpp"
#include "calc/expr/limits.hpp"
#include "calc/expr/number.hpp"
#include "calc/expr/parentheses.hpp"
#include "calc/expr/parser.hpp"
#include "calc/expr/variables.hpp"

using namespace calc::expr;
using Catch::Matchers::WithinULP;

namespace {

using Names = std::vector<std::string>;

// The value of `text` in `context`; Context{} is a new session's: radians, Ans = 0, and no
// variables.
double value_of(std::string_view text, const Context& context = {}) {
    const Result<LineValue> result = evaluate_line(text, context);
    INFO("input: " << text);
    if (!result) FAIL("unexpected error: " << result.error().message);
    return result->value;
}

double value_of(std::string_view text, AngleMode mode) {
    return value_of(text, Context{.angle_mode = mode});
}

Error error_of(std::string_view text, const Context& context = {}) {
    const Result<LineValue> result = evaluate_line(text, context);
    INFO("input: " << text);
    if (result) FAIL("expected an error, got " << result->value);
    return result.error();
}

// The fully parenthesized form of the parsed input, e.g. "(1 + (2 * 3))".
std::string tree_of(std::string_view text) {
    const Result<Statement> statement = parse(text, {});
    INFO("input: " << text);
    if (!statement) FAIL("unexpected error: " << statement.error().message);
    return to_string(*statement->expression);
}

// The names that the lexer finds in the input, in order, such as {"pi", "e"} for "pie".
Names names_in(std::string_view text) {
    const Result<std::vector<Token>> tokens = tokenize(text);
    INFO("input: " << text);
    if (!tokens) FAIL("unexpected error: " << tokens.error().message);
    Names names;
    for (const Token& token : *tokens) {
        if (token.kind == TokenKind::Name) {
            names.emplace_back(text.substr(token.span.begin, token.span.end - token.span.begin));
        }
    }
    return names;
}

void check_error(std::string_view text, ErrorKind kind, std::string_view message, std::size_t begin,
                 std::size_t end, const Context& context) {
    const Error error = error_of(text, context);
    INFO("input: " << text);
    CHECK(error.kind == kind);
    CHECK(error.message == message);
    CHECK(error.span.begin == begin);
    CHECK(error.span.end == end);
}

void check_error(std::string_view text, ErrorKind kind, std::string_view message, std::size_t begin,
                 std::size_t end, AngleMode mode = AngleMode::Radians) {
    check_error(text, kind, message, begin, end, Context{.angle_mode = mode});
}

// What evaluate_line gives for a line that works: its value, and where to store it.
LineValue line_of(std::string_view text, const Context& context = {}) {
    const Result<LineValue> result = evaluate_line(text, context);
    INFO("input: " << text);
    if (!result) FAIL("unexpected error: " << result.error().message);
    return *result;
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

TEST_CASE("The whole input must be one expression (S3)") {
    check_error("1+2 junk", ErrorKind::Syntax, "Unknown name 'junk'", 4, 8);
    check_error("1 2", ErrorKind::Syntax, "Missing an operator before '2' (write * to multiply)", 2,
                3);
    check_error("2x", ErrorKind::Syntax, "Unknown name 'x'", 1, 2);
    check_error("1+2)", ErrorKind::Syntax, "Unmatched ')'", 3, 4);
}

TEST_CASE("Incomplete expressions are rejected (S4, S5)") {
    check_error("", ErrorKind::Syntax, "The input is empty", 0, 0);
    check_error("1+", ErrorKind::Syntax, "The expression is incomplete", 2, 2);
    check_error("-", ErrorKind::Syntax, "The expression is incomplete", 1, 1);
    check_error("(", ErrorKind::Syntax, "The expression is incomplete", 1, 1);
    // The parser wants every ')'. At the prompt, (1+2 is 3 (step 13), but only because Session
    // adds the ')' first (close_parentheses).
    check_error("(1+2", ErrorKind::Syntax, "Missing ')' to close this '('", 0, 1);
    check_error("((1+2)", ErrorKind::Syntax, "Missing ')' to close this '('", 0, 1);
    // At the prompt, *2 goes on from Ans (S7), but only because Session adds Ans in front.
    check_error("*2", ErrorKind::Syntax, "Missing a number before '*'", 0, 1);
    check_error("()", ErrorKind::Syntax, "Missing a number before ')'", 1, 2);
    check_error("+2", ErrorKind::Syntax,
                "Missing a number before '+' (a leading + is not supported)", 0, 1);
    check_error("1++2", ErrorKind::Syntax,
                "Missing a number before '+' (a leading + is not supported)", 2, 3);
}

TEST_CASE("Characters outside the grammar are rejected (R1)") {
    check_error("1$", ErrorKind::Syntax, "Unexpected character '$'", 1, 2);
    check_error("1\x01", ErrorKind::Syntax, "Unexpected control character (code 1)", 1, 2);

    // Besides ASCII, only the symbols π √ × ÷ − → ► are accepted (step 13). The error marks
    // the one character that is not, such as the snowman of U13.5 (3 bytes in UTF-8).
    const auto unexpected = [](std::string_view character) {
        return std::format(
            "Unexpected character '{}' (besides ASCII, only π √ × ÷ − → ► are accepted)",
            character);
    };
    check_error("2☃3", ErrorKind::Syntax, unexpected("☃"), 1, 4);
    check_error("2☃☃3", ErrorKind::Syntax, unexpected("☃"), 1, 4);  // only the first one
    check_error("π+☃", ErrorKind::Syntax, unexpected("☃"), 3, 6);
    check_error("2·3", ErrorKind::Syntax, unexpected("·"), 1, 3);  // the middle dot, U+00B7
    check_error("1–2", ErrorKind::Syntax, unexpected("–"), 1,
                4);  // the en dash, U+2013 (Option and - on a Mac): not the minus sign
    check_error("2²", ErrorKind::Syntax, unexpected("²"), 1, 3);
    check_error("2中3", ErrorKind::Syntax, unexpected("中"), 1, 4);
    // A full-width form, as Chinese input methods type it, is a wide copy of an ASCII
    // character: the message names that character.
    check_error("2*（3+4）", ErrorKind::Syntax,
                "Unexpected character '（' (a full-width character: write '(' instead)", 2, 5);
    check_error("１+1", ErrorKind::Syntax,
                "Unexpected character '１' (a full-width character: write '1' instead)", 0, 3);
    check_error("root(8，3)", ErrorKind::Syntax,
                "Unexpected character '，' (a full-width character: write ',' instead)", 6, 9);
    // Bytes that are not UTF-8, and control characters, are not copied into the message.
    check_error(
        "2\xFF"
        "3",
        ErrorKind::Syntax, "Unexpected byte (code 255): not a UTF-8 character", 1, 2);
    check_error(
        "2\xE2\x98"
        "3",
        ErrorKind::Syntax, "Unexpected byte (code 226): not a UTF-8 character", 1,
        2);  // a character cut short
    check_error("2\xC2\x85", ErrorKind::Syntax, "Unexpected control character (code 133)", 1, 3);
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
        "A negative number can only be raised to a whole-number power (for a root, use "
        "cbrt(-8) or root(-8, 3))";
    // The error marks the whole power.
    check_error("(-8)^(1/3)", ErrorKind::Domain, message, 0, 10);
    check_error("1+(-2)^0.5", ErrorKind::Domain, message, 2, 10);
    check_error("(-8)^(-1/3)", ErrorKind::Domain, message, 0, 11);
    // Only the exponent's value counts: 2/2 is exactly 1.
    CHECK(value_of("(-8)^(2/2)") == -8);
    CHECK(value_of("(-2)^2") == 4);
    CHECK(value_of("(-2)^-1") == -0.5);
    CHECK(value_of("(-1)^1e300") == 1);  // every double this large is a whole number
    // The two calls that the message suggests.
    CHECK(value_of("cbrt(-8)") == -2);
    CHECK(value_of("root(-8, 3)") == -2);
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

TEST_CASE("A run of letters is split into built-in names and single letters (R6)") {
    // At each letter: the longest built-in name that starts there, or else one letter.
    CHECK(names_in("pi") == Names{"pi"});
    CHECK(names_in("pie") == Names{"pi", "e"});
    CHECK(names_in("epi") == Names{"e", "pi"});
    CHECK(names_in("exp(1)") == Names{"exp"});  // exp is longer than e
    CHECK(names_in("expi") == Names{"exp", "i"});
    CHECK(names_in("ex") == Names{"e", "x"});
    CHECK(names_in("lnx") == Names{"ln", "x"});
    CHECK(names_in("logpi") == Names{"log", "pi"});
    CHECK(names_in("sqrtabs") == Names{"sqrt", "abs"});
    CHECK(names_in("asin(1)") == Names{"asin"});  // asin is longer than a
    CHECK(names_in("atan") == Names{"atan"});
    CHECK(names_in("sinpi") == Names{"sin", "pi"});
    CHECK(names_in("cosh") == Names{"cos", "h"});
    CHECK(names_in("2pir") == Names{"pi", "r"});
    CHECK(names_in("junk") == Names{"j", "u", "n", "k"});
    CHECK(names_in("x2y") == Names{"x", "y"});  // a digit is not part of a name
    CHECK(names_in("pi e") == Names{"pi", "e"});
    // The case must be the same: PI is the two letters P and I.
    CHECK(names_in("PI") == Names{"P", "I"});
    CHECK(names_in("Exp") == Names{"E", "x", "p"});
    CHECK(names_in("ans") == Names{"a", "n", "s"});
    // Ans is one name, never A, n and s (R10).
    CHECK(names_in("Ans") == Names{"Ans"});
    CHECK(names_in("Anspi") == Names{"Ans", "pi"});
    // An e right after a number still starts an exponent (R4), so 2e3 has no names.
    CHECK(names_in("2e3") == Names{});
    // Names have no underscores.
    check_error("a_b", ErrorKind::Syntax, "Unexpected character '_'", 1, 2);
}

TEST_CASE("Every built-in name has an example that works") {
    for (const BuiltinInfo& builtin : builtins()) {
        INFO("name: " << builtin.name);
        CHECK(find_builtin(builtin.name) == &builtin);
        for (const AngleMode mode : {AngleMode::Radians, AngleMode::Degrees}) {
            CHECK(evaluate_line(builtin.example, Context{.angle_mode = mode}).has_value());
        }
        const Result<Statement> statement = parse(builtin.example, {});
        REQUIRE(statement.has_value());
        CHECK(to_string(*statement->expression).find(builtin.name) != std::string::npos);
    }
    CHECK(find_builtin("PI") == nullptr);
    CHECK(find_builtin_ignoring_case("PI") == find_builtin("pi"));
    CHECK(find_builtin_ignoring_case("x") == nullptr);
    CHECK(find_builtin_ignoring_case("ANS") == find_builtin("Ans"));
    CHECK(longest_builtin_prefix("exp") == find_builtin("exp"));
    CHECK(longest_builtin_prefix("ex") == find_builtin("e"));
    CHECK(longest_builtin_prefix("x") == nullptr);
}

TEST_CASE("The constants pi and e (R8)") {
    CHECK(value_of("pi") == std::numbers::pi);
    CHECK(value_of("e") == std::numbers::e);
    CHECK(value_of("2*e") == 2 * std::numbers::e);
    CHECK(format_for_display(value_of("pi")) == "3.141592654");
    CHECK(format_for_display(value_of("e")) == "2.718281828");
    CHECK(format_for_display(value_of("2*e")) == "5.436563657");
    CHECK(tree_of("2*pi") == "(2 * pi)");
    CHECK(tree_of("-pi^2") == "(-(pi ^ 2))");
    CHECK(tree_of("e^2") == "(e ^ 2)");
    // R4 still comes first, also before a left-out * (R9): 2e is an incomplete exponent,
    // never 2 times e. When no sign follows the e, the message says how to write the
    // multiplication: by the constant e, by exp or by the variable E.
    check_error("2e", ErrorKind::Syntax,
                "Incomplete exponent in '2e': write digits after the e, as in 2e5 (2 times the "
                "constant e is 2*e)",
                0, 2);
    check_error("1.5e", ErrorKind::Syntax,
                "Incomplete exponent in '1.5e': write digits after the e, as in 2e5 (1.5 times "
                "the constant e is 1.5*e)",
                0, 4);
    check_error("2exp(1)", ErrorKind::Syntax,
                "Incomplete exponent in '2e': write digits after the e, as in 2e5 (2 times "
                "exp(...) is 2*exp(...))",
                0, 2);
    check_error("2ex", ErrorKind::Syntax,
                "Incomplete exponent in '2e': write digits after the e, as in 2e5 (2 times the "
                "constant e is 2*e)",
                0, 2);
    check_error("2E", ErrorKind::Syntax,
                "Incomplete exponent in '2E': write digits after the e, as in 2e5 (2 times the "
                "variable E is 2*E)",
                0, 2, Context{.variables = {{'E', 1}}});
    check_error("2e+", ErrorKind::Syntax,
                "Incomplete exponent in '2e+': write digits after the e, as in 2e5", 0, 3);
}

TEST_CASE("Ans is the number in the context: the last result (R10)") {
    CHECK(value_of("Ans") == 0);  // a new session
    const Context context{.ans = 13};
    CHECK(value_of("Ans", context) == 13);
    CHECK(value_of("Ans*2", context) == 26);
    CHECK(value_of("Ans+Ans", context) == 26);
    CHECK(value_of("-Ans", context) == -13);
    CHECK(value_of("sqrt(Ans+3)", context) == 4);
    CHECK(tree_of("Ans*2") == "(Ans * 2)");
    // Ans is one number, like a number in parentheses: with Ans = -2, Ans^2 is (-2)^2.
    CHECK(value_of("Ans^2", Context{.ans = -2}) == 4);
    CHECK(value_of("-Ans^2", Context{.ans = -2}) == -4);
    // Every bit of the result counts, not the 10 digits on the screen: Ans = 2/3, then
    // Ans*3 is exactly 2, where 0.6666666667*3 would be 2.0000000001.
    CHECK(value_of("Ans*3", Context{.ans = 2.0 / 3}) == 2);
    // The angle mode does not change Ans; it only matters to the functions.
    CHECK(value_of("sin(Ans)", Context{.angle_mode = AngleMode::Degrees, .ans = 30}) == 0.5);
    // Ans takes no arguments, like pi: Ans(2) is Ans times 2 (R9).
    CHECK(value_of("Ans(2)", Context{.ans = 13}) == 26);
}

TEST_CASE("A line that starts with an operator goes on from Ans (S7)") {
    CHECK(with_ans("*2") == "Ans*2");
    CHECK(with_ans("+1") == "Ans+1");
    CHECK(with_ans("/4") == "Ans/4");
    CHECK(with_ans("^2") == "Ans^2");
    CHECK(with_ans("  *2") == "Ans  *2");  // spaces may come first (R2)
    CHECK(with_ans("\t^2") == "Ans\t^2");
    CHECK(with_ans("*") == "Ans*");  // still incomplete (S5), but now the error says so
    CHECK(value_of(with_ans("*2"), Context{.ans = 13}) == 26);
    // A minus sign starts a negative number (S2); other lines stay as they are.
    for (const std::string_view line : {"-2", "2*3", "(*2)", "Ans*2", "pi", "", "   "}) {
        INFO("line: '" << line << "'");
        CHECK_FALSE(needs_ans(line));
        CHECK(with_ans(line) == line);
    }
}

TEST_CASE("A function call is an operand (S6)") {
    CHECK(tree_of("sqrt(16)") == "sqrt(16)");
    CHECK(tree_of("sqrt (16)") == "sqrt(16)");  // spaces are allowed before '('
    CHECK(tree_of("root(8, 3)") == "root(8, 3)");
    CHECK(tree_of("root(8,3)") == "root(8, 3)");
    CHECK(tree_of("sqrt(1+2)*3") == "(sqrt((1 + 2)) * 3)");
    CHECK(tree_of("-sqrt(4)^2") == "(-(sqrt(4) ^ 2))");
    CHECK(tree_of("2^sqrt(4)") == "(2 ^ sqrt(4))");
    CHECK(tree_of("abs(-pi)") == "abs((-pi))");
    CHECK(tree_of("root(root(64, 2), 3)") == "root(root(64, 2), 3)");
    CHECK(value_of("-sqrt(4)^2") == -4);
    CHECK(value_of("2^sqrt(4)") == 4);
    CHECK(value_of("sqrt(9)+root(8, 3)*2") == 7);
}

TEST_CASE("Mistakes in a function call are syntax errors (S6)") {
    check_error("sqrt 16", ErrorKind::Syntax, "Missing '(' after sqrt, as in sqrt(2)", 0, 4);
    check_error("sqrt", ErrorKind::Syntax, "Missing '(' after sqrt, as in sqrt(2)", 0, 4);
    check_error("2*root", ErrorKind::Syntax, "Missing '(' after root, as in root(8, 3)", 2, 6);
    // Too few arguments: the mark is on the ')' where the next one would go.
    check_error("sqrt()", ErrorKind::Syntax, "Missing an argument: sqrt takes 1, as in sqrt(2)", 5,
                6);
    check_error("root(8)", ErrorKind::Syntax, "Missing an argument: root takes 2, as in root(8, 3)",
                6, 7);
    check_error("root()", ErrorKind::Syntax, "Missing an argument: root takes 2, as in root(8, 3)",
                5, 6);
    // Too many: the mark is on the extra arguments.
    check_error("sqrt(1, 2)", ErrorKind::Syntax, "Too many arguments: sqrt takes 1, as in sqrt(2)",
                8, 9);
    check_error("root(8, 3, 1, 2)", ErrorKind::Syntax,
                "Too many arguments: root takes 2, as in root(8, 3)", 11, 15);
    // The rules for parentheses and operands are the same as anywhere else.
    check_error("sqrt(16", ErrorKind::Syntax, "Missing ')' to close this '('", 4, 5);
    check_error("sqrt(1 2)", ErrorKind::Syntax,
                "Missing an operator before '2' (write * to multiply)", 7, 8);
    check_error("sqrt(4))", ErrorKind::Syntax, "Unmatched ')'", 7, 8);
    check_error("root(,3)", ErrorKind::Syntax, "Missing a number before ','", 5, 6);
    check_error("root(8,)", ErrorKind::Syntax, "Missing a number before ')'", 7, 8);
    // sqrt(4)pi, pi(2) and pie are not mistakes: they multiply (R9).
    check_error("sqrt(4)2 2", ErrorKind::Syntax,
                "Missing an operator before '2' (write * to multiply)", 9, 10);
    // A comma only separates arguments.
    check_error("1,5", ErrorKind::Syntax,
                "A ',' only separates the arguments of a function, as in root(8, 3)", 1, 2);
    check_error("(1,5)", ErrorKind::Syntax,
                "A ',' only separates the arguments of a function, as in root(8, 3)", 2, 3);
}

TEST_CASE("Unknown names are errors, with a hint for one that differs only in case (R7)") {
    check_error("x", ErrorKind::Syntax, "Unknown name 'x'", 0, 1);
    check_error("2*x+1", ErrorKind::Syntax, "Unknown name 'x'", 2, 3);
    check_error("floor(2.5)", ErrorKind::Syntax, "Unknown name 'floor'", 0, 5);
    // The mark covers the unknown letters together, not the built-in names next to them.
    check_error("pijunk", ErrorKind::Syntax, "Unknown name 'junk'", 2, 6);
    check_error("xe", ErrorKind::Syntax, "Unknown name 'x'", 0, 1);
    check_error("sqrt(y)", ErrorKind::Syntax, "Unknown name 'y'", 5, 6);
    // The hint: the whole run of letters, or its unknown letters, is a built-in name apart
    // from upper and lower case.
    constexpr std::string_view case_hint = " (names are case-sensitive: did you mean ";
    check_error("PI", ErrorKind::Syntax,
                std::string("Unknown name 'PI'") + case_hint.data() + "'pi'?)", 0, 2);
    check_error("2*Pi", ErrorKind::Syntax,
                std::string("Unknown name 'Pi'") + case_hint.data() + "'pi'?)", 2, 4);
    check_error("E", ErrorKind::Syntax,
                std::string("Unknown name 'E'") + case_hint.data() + "'e'?)", 0, 1);
    check_error("ans", ErrorKind::Syntax,
                std::string("Unknown name 'ans'") + case_hint.data() + "'Ans'?)", 0, 3);
    check_error("ANS+1", ErrorKind::Syntax,
                std::string("Unknown name 'ANS'") + case_hint.data() + "'Ans'?)", 0, 3);
    check_error("SQRT(16)", ErrorKind::Syntax,
                std::string("Unknown name 'SQRT'") + case_hint.data() + "'sqrt'?)", 0, 4);
    check_error("Sqrt(16)", ErrorKind::Syntax,
                std::string("Unknown name 'Sqrt'") + case_hint.data() + "'sqrt'?)", 0, 4);
    check_error("Ln(2)", ErrorKind::Syntax,
                std::string("Unknown name 'Ln'") + case_hint.data() + "'ln'?)", 0, 2);
    check_error("sqrt(PI)", ErrorKind::Syntax,
                std::string("Unknown name 'PI'") + case_hint.data() + "'pi'?)", 5, 7);
    // eXP starts with the constant e, but the whole run is exp apart from case.
    check_error("eXP(1)", ErrorKind::Syntax,
                std::string("Unknown name 'eXP'") + case_hint.data() + "'exp'?)", 0, 3);
    // pi is right in piE; only the E is unknown.
    check_error("piE", ErrorKind::Syntax,
                std::string("Unknown name 'E'") + case_hint.data() + "'e'?)", 2, 3);
    check_error("Pie", ErrorKind::Syntax,
                std::string("Unknown name 'Pi'") + case_hint.data() + "'pi'?)", 0, 2);
}

TEST_CASE("A variable is one letter, any letter except the constant e (R11)") {
    for (const std::string_view name : {"A", "Z", "a", "x", "E", "s"}) {
        INFO("name: " << name);
        CHECK(is_variable_name(name));
    }
    for (const std::string_view name : {"e", "pi", "AB", "Ans", "", "1", "_", "π"}) {
        INFO("name: " << name);
        CHECK_FALSE(is_variable_name(name));
    }
}

TEST_CASE("A variable is the number that the context has for it (R11)") {
    const Context context{.variables = {{'A', 5}, {'b', 0.5}}};
    CHECK(value_of("A", context) == 5);
    CHECK(value_of("A*b", context) == 2.5);
    CHECK(value_of("-A^2", context) == -25);  // one number, like Ans
    CHECK(value_of("sqrt(A+4)", context) == 3);
    // Every bit of the value counts, not the 10 digits on the screen.
    CHECK(value_of("A*3", Context{.variables = {{'A', 1.0 / 3}}}) == 1);
    // In the tree, a variable is its letter.
    const Result<Statement> statement = parse("2*A+b", context.variables);
    REQUIRE(statement.has_value());
    CHECK(to_string(*statement->expression) == "((2 * A) + b)");

    // A letter without a value is an unknown name (R7). A and a are different variables,
    // and the message suggests the one that has a value.
    constexpr std::string_view case_hint = " (names are case-sensitive: did you mean ";
    check_error("A*C", ErrorKind::Syntax, "Unknown name 'C'", 2, 3, context);
    check_error("a", ErrorKind::Syntax,
                std::string("Unknown name 'a'") + case_hint.data() + "'A'?)", 0, 1, context);
    check_error("2*B", ErrorKind::Syntax,
                std::string("Unknown name 'B'") + case_hint.data() + "'b'?)", 2, 3, context);
    // The mark covers the unknown letters next to each other, up to a variable with a value.
    check_error("Cbx", ErrorKind::Syntax, "Unknown name 'C'", 0, 1, context);
    // A built-in name that differs only in case is suggested first: PI is P and I, and I
    // has a value, but pi is the likely meaning.
    check_error("PI", ErrorKind::Syntax,
                std::string("Unknown name 'PI'") + case_hint.data() + "'pi'?)", 0, 2,
                Context{.variables = {{'I', 1}}});
    // R9: 2x is 2 times x when x has a value, and an unknown name when it has none.
    check_error("2x", ErrorKind::Syntax, "Unknown name 'x'", 1, 2);
    CHECK(value_of("2x", Context{.variables = {{'x', 1.5}}}) == 3);

    // parse() lets a variable through only if it has a value. A tree evaluated in another
    // context, where the variable has none, is an error too, not a made-up value.
    const Result<Statement> with_a = parse("A", context.variables);
    REQUIRE(with_a.has_value());
    const Result<double> without_a = evaluate(*with_a->expression, Context{});
    REQUIRE_FALSE(without_a.has_value());
    CHECK(without_a.error().message == "Unknown name 'A'");
}

TEST_CASE("A line can end with -> and a variable, to store its value (S8)") {
    LineValue line = line_of("5->A");
    CHECK(line.value == 5);
    CHECK(line.store_into == 'A');
    // The whole line is stored: -> comes after everything else.
    line = line_of("1+2*3->b");
    CHECK(line.value == 7);
    CHECK(line.store_into == 'b');
    // Spaces may come around -> (R2), and the variable need not have a value yet.
    CHECK(line_of("  2 ^ 3  ->  x ").store_into == 'x');
    CHECK_FALSE(line_of("1+2").store_into.has_value());
    // The value is calculated with the old value. Storing is up to the caller (Session).
    const Context context{.variables = {{'A', 5}}};
    line = line_of("A+1->A", context);
    CHECK(line.value == 6);
    CHECK(line.store_into == 'A');
    CHECK(context.variables.at('A') == 5);

    // -> is one token, so - and > must be written together.
    const Result<std::vector<Token>> tokens = tokenize("5->A");
    REQUIRE(tokens.has_value());
    REQUIRE(tokens->size() == 4);
    CHECK((*tokens)[1].kind == TokenKind::Store);
    CHECK((*tokens)[1].span.begin == 1);
    CHECK((*tokens)[1].span.end == 3);
    CHECK(tree_of("5--2") == "(5 - (-2))");  // two minus signs are not an arrow
}

TEST_CASE("Mistakes with -> are syntax errors (S8)") {
    // Only a variable can be stored into (R8).
    check_error("3->pi", ErrorKind::Syntax, "Cannot store into pi: it is a constant", 3, 5);
    check_error("3->e", ErrorKind::Syntax, "Cannot store into e: it is a constant", 3, 4);
    check_error("3->Ans", ErrorKind::Syntax, "Cannot store into Ans: it is always the last result",
                3, 6);
    check_error("3->sqrt", ErrorKind::Syntax, "Cannot store into sqrt: it is a function", 3, 7);
    check_error("5->", ErrorKind::Syntax, "Missing a variable after '->', as in 5->A", 3, 3);
    check_error("5->2", ErrorKind::Syntax, "Only a variable can come after '->', as in 5->A", 3, 4);
    check_error("5->(A)", ErrorKind::Syntax, "Only a variable can come after '->', as in 5->A", 3,
                4);
    // One letter, and then the end of the line, or >Frac (step 11).
    const std::string after_a =
        "Nothing can come after '->A' except >Frac: a variable is one letter";
    check_error("5->AB", ErrorKind::Syntax, after_a, 4, 5);
    check_error("1->A+1", ErrorKind::Syntax, after_a, 4, 6);
    check_error("1->A->B", ErrorKind::Syntax, after_a, 4, 7);
    // -> stores the value of the whole line, so it is never inside parentheses or a call.
    const std::string at_end = "'->' can only come at the end of the line, as in (1+2)*3->A";
    check_error("(1->A)", ErrorKind::Syntax, at_end, 2, 4);
    check_error("sqrt(4->A)", ErrorKind::Syntax, at_end, 6, 8);
    check_error("root(8->A, 3)", ErrorKind::Syntax, at_end, 6, 8);
    // Something must come before it. (Session puts Ans in front of a line that starts with
    // ->, see the next test.)
    check_error("->A", ErrorKind::Syntax, "Missing a number before '->'", 0, 2);
    check_error("1+->A", ErrorKind::Syntax, "Missing a number before '->'", 2, 4);
    // > alone is not the arrow.
    const std::string no_space =
        "Unexpected character '>' (write -> or >Frac with no space inside, as in 5->A or "
        "0.75>Frac)";
    check_error("5- >A", ErrorKind::Syntax, no_space, 3, 4);
    check_error("5>A", ErrorKind::Syntax, no_space, 1, 2);
    // An error in the expression is reported as usual; then there is nothing to store.
    check_error("1/0->A", ErrorKind::DivideByZero, "Division by zero", 2, 3);
}

TEST_CASE("A line that starts with -> stores Ans (S7, step 9)") {
    CHECK(needs_ans("->A"));
    CHECK(needs_ans("  ->A"));  // spaces may come first (R2)
    CHECK(with_ans("->A") == "Ans->A");
    const LineValue line = line_of(with_ans("->A"), Context{.ans = 12});
    CHECK(line.value == 12);
    CHECK(line.store_into == 'A');
    // A minus sign alone starts a negative number (S2), also before a store, and - with a
    // space before > is not the arrow.
    for (const std::string_view text : {"-", "-2->A", "- >A", "-->A"}) {
        INFO("line: '" << text << "'");
        CHECK_FALSE(needs_ans(text));
    }
}

TEST_CASE(">Frac at the end of a line shows the value as a fraction (step 11)") {
    // One token, written with no space inside and in this case.
    const Result<std::vector<Token>> tokens = tokenize("0.75>Frac");
    REQUIRE(tokens);
    REQUIRE(tokens->size() == 3);
    CHECK((*tokens)[1].kind == TokenKind::ToFraction);
    CHECK((*tokens)[1].span.begin == 4);
    CHECK((*tokens)[1].span.end == 9);
    // The value is the same: only as_fraction says how to show it.
    const LineValue fraction = line_of("0.75>Frac");
    CHECK(fraction.value == 0.75);
    CHECK(fraction.as_fraction);
    CHECK_FALSE(fraction.store_into);
    CHECK_FALSE(line_of("0.75").as_fraction);
    CHECK(line_of(" 1/3+1/6 >Frac\t").as_fraction);   // spaces and tabs around it (R2)
    CHECK(tree_of("1+2*3>Frac") == "(1 + (2 * 3))");  // after the whole expression
    // After -> and a variable: the value is stored, and shown as a fraction.
    const LineValue stored = line_of("1/3->A>Frac");
    CHECK(stored.value == 1.0 / 3);
    CHECK(stored.store_into == 'A');
    CHECK(stored.as_fraction);
}

TEST_CASE("Mistakes with >Frac are syntax errors (step 11)") {
    // Names are case-sensitive (R7), and so is >Frac.
    check_error("0.75>frac", ErrorKind::Syntax,
                "Unknown name '>frac' (names are case-sensitive: did you mean '>Frac'?)", 4, 9);
    check_error("0.75>FRAC", ErrorKind::Syntax,
                "Unknown name '>FRAC' (names are case-sensitive: did you mean '>Frac'?)", 4, 9);
    // It is one token, so nothing can come between > and Frac.
    const std::string no_space =
        "Unexpected character '>' (write -> or >Frac with no space inside, as in 5->A or "
        "0.75>Frac)";
    check_error("0.75> Frac", ErrorKind::Syntax, no_space, 4, 5);
    check_error("0.75>Fr", ErrorKind::Syntax, no_space, 4, 5);
    check_error("0.75>", ErrorKind::Syntax, no_space, 4, 5);
    check_error("1>2", ErrorKind::Syntax, no_space, 1, 2);  // not a comparison
    // It shows the value of the whole line, so it is never inside parentheses or a call.
    const std::string at_end = "'>Frac' can only come at the end of the line, as in 1/4+1/2>Frac";
    check_error("(0.75>Frac)", ErrorKind::Syntax, at_end, 5, 10);
    check_error("sqrt(0.25>Frac)", ErrorKind::Syntax, at_end, 9, 14);
    check_error("root(8>Frac, 3)", ErrorKind::Syntax, at_end, 6, 11);
    // And nothing comes after it: -> comes before it.
    const std::string after = "Nothing can come after '>Frac': it ends the line, as in 1/3->A>Frac";
    check_error("0.75>Frac+1", ErrorKind::Syntax, after, 9, 11);
    check_error("0.75>Frac->A", ErrorKind::Syntax, after, 9, 12);
    check_error("0.75>Frac>Frac", ErrorKind::Syntax, after, 9, 14);
    check_error("0.75>Frac 2", ErrorKind::Syntax, after, 10, 11);
    check_error("1->A>Frac+1", ErrorKind::Syntax, after, 9, 11);
    // Something must come before it. (Session puts Ans in front of a line that starts with
    // >, see the next test.)
    check_error(">Frac", ErrorKind::Syntax, "Missing a number before '>Frac'", 0, 5);
    check_error("1+>Frac", ErrorKind::Syntax, "Missing a number before '>Frac'", 2, 7);
    // An error in the expression is reported as usual.
    check_error("1/0>Frac", ErrorKind::DivideByZero, "Division by zero", 2, 3);
}

TEST_CASE("A line that starts with > shows Ans as a fraction (S7, step 11)") {
    CHECK(needs_ans(">Frac"));
    CHECK(needs_ans("  >Frac"));  // spaces may come first (R2)
    CHECK(needs_ans(">"));        // so > typed on an empty line shows Ans> at once
    CHECK(with_ans(">Frac") == "Ans>Frac");
    CHECK(with_ans("->A>Frac") == "Ans->A>Frac");
    const LineValue line = line_of(with_ans(">Frac"), Context{.ans = 0.75});
    CHECK(line.value == 0.75);
    CHECK(line.as_fraction);
    CHECK_FALSE(needs_ans("0.75>Frac"));
    // A > that is not >Frac is an error after Ans too, at the same place in the line.
    check_error(with_ans(">frac"), ErrorKind::Syntax,
                "Unknown name '>frac' (names are case-sensitive: did you mean '>Frac'?)", 3, 8);
}

TEST_CASE("Two operands with nothing between them are multiplied (R9, step 12)") {
    const Context context{.variables = {{'A', 3}, {'B', 5}, {'X', 2}}};
    const auto tree = [&](std::string_view text) {
        const Result<Statement> statement = parse(text, context.variables);
        INFO("input: " << text);
        if (!statement) FAIL("unexpected error: " << statement.error().message);
        return to_string(*statement->expression);
    };
    const auto value = [&](std::string_view text) { return value_of(text, context); };

    // U12.2: it binds like * and /, from the left, as on a TI-84 (decision 6). So 1/2X is
    // (1/2)*X, not 1/(2*X).
    CHECK(value("1/2X") == 1);
    CHECK(value("6/2(1+2)") == 9);
    CHECK(value("2^3(2)") == 16);
    CHECK(value("(1+2)3") == 9);
    CHECK(value("X(3)") == 6);
    CHECK(tree("1/2X") == "((1 / 2) * X)");
    CHECK(tree("6/2(1+2)") == "((6 / 2) * (1 + 2))");
    CHECK(tree("2^3(2)") == "((2 ^ 3) * 2)");
    CHECK(tree("1/2pi") == "((1 / 2) * pi)");
    CHECK(tree("1/(2pi)") == "(1 / (2 * pi))");
    CHECK(tree("A/BX") == "((A / B) * X)");
    CHECK(tree("2AB") == "((2 * A) * B)");
    CHECK(tree("2A^2") == "(2 * (A ^ 2))");  // ^ binds tighter
    CHECK(tree("-2A") == "((-2) * A)");      // like -2*A
    CHECK(tree("1+2A") == "(1 + (2 * A))");  // + binds looser
    CHECK(tree("2^-3A") == "((2 ^ (-3)) * A)");

    // Before a name or '(': after a number, a name or ')'.
    CHECK(tree("2pi") == "(2 * pi)");
    CHECK(tree("2A") == "(2 * A)");
    CHECK(tree("2sqrt(9)") == "(2 * sqrt(9))");
    CHECK(tree("2Ans") == "(2 * Ans)");
    CHECK(tree("2(3+4)") == "(2 * (3 + 4))");
    CHECK(tree("AB") == "(A * B)");
    CHECK(tree("pie") == "(pi * e)");
    CHECK(tree("Asqrt(9)") == "(A * sqrt(9))");
    CHECK(tree("A(3)") == "(A * 3)");
    CHECK(tree("pi(2)") == "(pi * 2)");
    CHECK(tree("Ans(2)") == "(Ans * 2)");
    CHECK(tree("(1+2)A") == "((1 + 2) * A)");
    CHECK(tree("sqrt(4)pi") == "(sqrt(4) * pi)");
    CHECK(tree("(1+2)(3+4)") == "((1 + 2) * (3 + 4))");
    CHECK(tree("sqrt(4)(9)") == "(sqrt(4) * 9)");
    // Before a number: only after ')'.
    CHECK(tree("(1+2)3") == "((1 + 2) * 3)");
    CHECK(tree("sqrt(4)2") == "(sqrt(4) * 2)");
    CHECK(tree("2^(1)3") == "((2 ^ 1) * 3)");
    CHECK(value("2pi") == 2 * std::numbers::pi);
    CHECK(format_for_display(value("2pi")) == "6.283185307");
    CHECK(value("2sqrt(9)") == 6);
    CHECK(value("(1+2)(3+4)") == 21);
    CHECK(value("AB") == 15);
    // A number right after a number or a name is a mistake (S3): "A2" looks more like A
    // with an index or a power than A times 2.
    check_error("2 3", ErrorKind::Syntax, "Missing an operator before '3' (write * to multiply)", 2,
                3, context);
    check_error("A2", ErrorKind::Syntax, "Missing an operator before '2' (write * to multiply)", 1,
                2, context);
    check_error("pi2", ErrorKind::Syntax, "Missing an operator before '2' (write * to multiply)", 2,
                3, context);
    check_error("Ans2", ErrorKind::Syntax, "Missing an operator before '2' (write * to multiply)",
                3, 4, context);
    check_error("(1+2)3 4", ErrorKind::Syntax,
                "Missing an operator before '4' (write * to multiply)", 7, 8, context);

    // Spaces only separate tokens (R2). R4 is about an e right after a number, so 2 e with a
    // space is 2 times e, while 2e3 is still 2000.
    CHECK(tree("2 pi") == "(2 * pi)");
    CHECK(tree("(1+2) 3") == "((1 + 2) * 3)");
    CHECK(tree("A B") == "(A * B)");
    CHECK(tree("2 e") == "(2 * e)");
    CHECK(tree("2 exp(1)") == "(2 * exp(1))");
    CHECK(value("2e3") == 2000);
    CHECK(value("2E3") == 2000);
    // A - after an operand is always a minus, never a left-out * before a negative number.
    CHECK(tree("2-3") == "(2 - 3)");
    CHECK(tree("2(-3)") == "(2 * (-3))");

    // An unknown name is still reported as one (R7), and a function still needs its '(' (S6).
    check_error("2y", ErrorKind::Syntax, "Unknown name 'y'", 1, 2, context);
    check_error("2Ajunk", ErrorKind::Syntax, "Unknown name 'junk'", 2, 6, context);
    check_error("2sqrt 9", ErrorKind::Syntax, "Missing '(' after sqrt, as in sqrt(2)", 1, 5,
                context);

    // With -> and >Frac (S8, S9).
    const LineValue stored = line_of("2A->B", context);
    CHECK(stored.value == 6);
    CHECK(stored.store_into == 'B');
    const LineValue fraction = line_of("1/2X>Frac", context);
    CHECK(fraction.value == 1);
    CHECK(fraction.as_fraction);
}

TEST_CASE("The symbols π √ × ÷ − → ► mean what their ASCII text means (R1, step 13)") {
    // U13.3: what the symbols calculate.
    CHECK(value_of("2π") == value_of("2pi"));
    CHECK(value_of("√(16)") == 4);
    CHECK(value_of("9÷3") == 3);
    CHECK(value_of("2×3") == 6);
    const LineValue stored = line_of("5→A");
    CHECK(stored.value == 5);
    CHECK(stored.store_into == 'A');

    // Each symbol is the same token as its ASCII text, so the rules are the same.
    CHECK(tree_of("2×3÷4−1") == "(((2 * 3) / 4) - 1)");
    CHECK(tree_of("−2^2") == "(-(2 ^ 2))");  // S2
    CHECK(tree_of("2^−1") == "(2 ^ (-1))");
    CHECK(tree_of("1/2π") == "((1 / 2) * pi)");  // R9, as for 1/2pi
    CHECK(tree_of("2√(9)π") == "((2 * sqrt(9)) * pi)");
    CHECK(tree_of("π(2)") == "(pi * 2)");
    CHECK(value_of("1÷3→A►Frac") == 1.0 / 3);
    const LineValue fraction = line_of("1÷3→A►Frac");
    CHECK(fraction.store_into == 'A');
    CHECK(fraction.as_fraction);
    CHECK(line_of("0.75►Frac").as_fraction);
    // π and √ are names of their own (R6): exπ is e, x and π, not exp.
    CHECK(names_in("2πr") == Names{"π", "r"});
    CHECK(names_in("exπ") == Names{"e", "x", "π"});
    CHECK(value_of("exπ", Context{.variables = {{'x', 2}}}) ==
          std::numbers::e * 2 * std::numbers::pi);

    // The errors are the same too. They mark the symbol and quote it as it was typed.
    check_error("π2", ErrorKind::Syntax, "Missing an operator before '2' (write * to multiply)", 2,
                3);
    check_error("2+×3", ErrorKind::Syntax, "Missing a number before '×'", 2, 4);
    check_error("√16", ErrorKind::Syntax, "Missing '(' after sqrt, as in sqrt(2)", 0, 3);
    check_error("3→π", ErrorKind::Syntax, "Cannot store into pi: it is a constant", 4, 6);
    check_error("5→", ErrorKind::Syntax, "Missing a variable after '→', as in 5→A", 4, 4);
    check_error("5→2", ErrorKind::Syntax, "Only a variable can come after '→', as in 5→A", 4, 5);
    check_error("5→AB", ErrorKind::Syntax,
                "Nothing can come after '→A' except >Frac: a variable is one letter", 5, 6);
    check_error("(1→A)", ErrorKind::Syntax,
                "'→' can only come at the end of the line, as in (1+2)*3→A", 2, 5);
    check_error("(0.75►Frac)", ErrorKind::Syntax,
                "'►Frac' can only come at the end of the line, as in 1/4+1/2►Frac", 5, 12);
    check_error("0.75►Frac+1", ErrorKind::Syntax,
                "Nothing can come after '►Frac': it ends the line, as in 1/3->A>Frac", 11, 13);
    // ► only starts ►Frac, as > only starts >Frac (step 11).
    const std::string_view lone_arrow =
        "Unexpected character '►' (write ►Frac with no space inside, as in 0.75►Frac)";
    check_error("0.75►", ErrorKind::Syntax, lone_arrow, 4, 7);
    check_error("0.75► Frac", ErrorKind::Syntax, lone_arrow, 4, 7);
    check_error("0.75►frac", ErrorKind::Syntax,
                "Unknown name '►frac' (names are case-sensitive: did you mean '►Frac'?)", 4, 11);
    // A symbol is a token of its own, never part of a longer one: not of a number (R4), and
    // − is not the - of ->.
    check_error("2e−3", ErrorKind::Syntax,
                "Incomplete exponent in '2e': write digits after the e, as in 2e5 (the sign of an "
                "exponent is written + or -, as in 2e-3)",
                0, 2);
    check_error("5−>A", ErrorKind::Syntax,
                "Unexpected character '>' (write -> or >Frac with no space inside, as in 5->A or "
                "0.75>Frac)",
                4, 5);
}

TEST_CASE("A line that starts with a symbol for an operator goes on from Ans (S7, step 13)") {
    CHECK(with_ans("×2") == "Ans×2");
    CHECK(with_ans("÷4") == "Ans÷4");
    CHECK(with_ans("→A") == "Ans→A");
    CHECK(with_ans("►Frac") == "Ans►Frac");
    CHECK(with_ans("  ×2") == "Ans  ×2");  // spaces may come first (R2)
    CHECK(value_of(with_ans("×2"), Context{.ans = 13}) == 26);
    // − is the minus sign: −2 is minus 2, as -2 is (S2).
    for (const std::string_view line : {"−2", "π", "√(4)", "2×3"}) {
        CAPTURE(line);
        CHECK_FALSE(needs_ans(line));
        CHECK(with_ans(line) == line);
    }
}

TEST_CASE("A '(' left open is closed at the end of its expression (S4, step 13)") {
    // U13.1: the ')' missing at the end of a line are added, as on a TI-84.
    CHECK(close_parentheses("2*(3+4") == "2*(3+4)");
    CHECK(close_parentheses("sqrt(16") == "sqrt(16)");
    CHECK(value_of(close_parentheses("2*(3+4")) == 14);
    CHECK(value_of(close_parentheses("sqrt(16")) == 4);
    // As many as are open, function calls too. U13.2: 2(3+4 and √(16, as typed on a TI-84.
    CHECK(close_parentheses("((1+2") == "((1+2))");
    CHECK(close_parentheses("sqrt(sqrt(16") == "sqrt(sqrt(16))");
    CHECK(close_parentheses("root(8, 3") == "root(8, 3)");
    CHECK(close_parentheses("(1+2)*(3") == "(1+2)*(3)");
    CHECK(close_parentheses("2(3+4") == "2(3+4)");
    CHECK(close_parentheses("√(16") == "√(16)");
    // The expression ends before -> or >Frac, as on a TI-84, so they go there: right after
    // its last token.
    CHECK(close_parentheses("2(3+4->A") == "2(3+4)->A");
    CHECK(close_parentheses("(1/3>Frac") == "(1/3)>Frac");
    CHECK(close_parentheses("(1/3->A>Frac") == "(1/3)->A>Frac");
    CHECK(close_parentheses("(1÷3→A►Frac") == "(1÷3)→A►Frac");
    CHECK(close_parentheses("(1+2 ->A") == "(1+2) ->A");
    CHECK(close_parentheses("(1+2  ") == "(1+2)  ");
    const LineValue stored = line_of(close_parentheses("2(3+4->A"));
    CHECK(stored.value == 14);
    CHECK(stored.store_into == 'A');
    // An expression that is not complete stays so; the error marks the ')' added.
    CHECK(close_parentheses("(") == "()");
    check_error(close_parentheses("(1+"), ErrorKind::Syntax, "Missing a number before ')'", 3, 4);
    check_error(close_parentheses("sqrt("), ErrorKind::Syntax,
                "Missing an argument: sqrt takes 1, as in sqrt(2)", 5, 6);

    // A line that is wrong anyway stays as it is, so that the error says why: a ')' too many,
    // a parenthesis after -> or >Frac, or an error from the lexer.
    for (const std::string_view line : {"(1+2))", "1+2)", "1)+(2", "(1->A)", "sqrt(4->A)", "(1->(A",
                                        "(0.75>Frac)", "(2e", "(2☃", "1+2", "(1+2)", "", "   "}) {
        CAPTURE(line);
        CHECK(close_parentheses(line) == line);
    }
    check_error(close_parentheses("(1->A)"), ErrorKind::Syntax,
                "'->' can only come at the end of the line, as in (1+2)*3->A", 2, 4);

    // The ')' added count toward the length limit, like the Ans of S7.
    const std::string spaces(kMaxInputLength - 4, ' ');
    REQUIRE(("((1" + spaces).size() == kMaxInputLength - 1);
    CHECK(close_parentheses("((1" + spaces) == "((1))" + spaces);
    check_error(close_parentheses("((1" + spaces), ErrorKind::Limit,
                "Input is too long: 1001 characters (the limit is 1000)", 1000, 1001);
}

TEST_CASE("Values of the functions (N9-N13)") {
    // Exact where the result is a whole number: sqrt is correctly rounded (IEEE 754), and
    // cbrt and root take the whole number k when k^n is exactly x.
    CHECK(value_of("sqrt(16)") == 4);
    CHECK(value_of("sqrt(0)") == 0);
    CHECK(value_of("sqrt(2)") == std::sqrt(2.0));
    CHECK(value_of("cbrt(-8)") == -2);
    CHECK(value_of("cbrt(27)") == 3);
    CHECK(value_of("cbrt(1000)") == 10);
    CHECK(value_of("cbrt(0)") == 0);
    CHECK_THAT(value_of("cbrt(2)"), WithinULP(1.2599210498948732, 1));
    CHECK(value_of("root(81, 4)") == 3);
    CHECK(value_of("root(-8, 3)") == -2);
    CHECK(value_of("root(-32, 5)") == -2);
    CHECK(value_of("root(8, 1)") == 8);
    CHECK(value_of("root(-8, 1)") == -8);
    CHECK(value_of("root(0, 5)") == 0);
    CHECK(value_of("root(16, 2)") == 4);
    // pow(x, 1.0/n) alone misses these in the last bit (1.0/n is rounded).
    CHECK(value_of("root(1e6, 6)") == 10);
    CHECK(value_of("root(16807, 5)") == 7);
    CHECK(value_of("root(1e10, 10)") == 10);
    CHECK(value_of("root(16807, 5)-7") == 0);
    // Not whole numbers: k^n is not x, so the result stays as pow gave it.
    CHECK_THAT(value_of("root(8, 4)"), WithinULP(1.681792830507429, 1));  // 2^4 is 16, not 8
    CHECK_THAT(value_of("root(64, 4)"), WithinULP(2.8284271247461903, 1));
    CHECK(value_of("root(8, 1e300)") == 1);  // a huge n: the loop that checks k^n still stops
    CHECK(value_of("abs(-3.5)") == 3.5);
    CHECK(value_of("abs(2)") == 2);
    CHECK(value_of("abs(0)") == 0);
    // exp, ln and log come from the C library, which is accurate to about the last bit but
    // not required to round correctly, so these allow 2 units in the last place. Only the
    // special values are exact: the C standard's Annex F (IEEE 754 support) requires
    // exp(0) = 1, log(1) = 0 and log10(1) = 0.
    CHECK(value_of("exp(0)") == 1);
    CHECK_THAT(value_of("exp(1)"), WithinULP(std::numbers::e, 2));
    CHECK(value_of("ln(1)") == 0);
    CHECK_THAT(value_of("ln(e)"), WithinULP(1.0, 2));
    CHECK_THAT(value_of("ln(2)"), WithinULP(std::numbers::ln2, 2));
    CHECK(value_of("log(1)") == 0);
    CHECK_THAT(value_of("log(1000)"), WithinULP(3.0, 2));
    CHECK_THAT(value_of("log(0.01)"), WithinULP(-2.0, 2));
    CHECK(format_for_display(value_of("exp(1)")) == "2.718281828");
    CHECK(format_for_display(value_of("log(1000)")) == "3");
    CHECK(format_for_display(value_of("ln(e)")) == "1");
}

TEST_CASE("Domain and argument errors of the functions (N10-N13)") {
    // The mark is on the argument that is wrong.
    check_error("sqrt(-1)", ErrorKind::Domain, "A negative number has no real square root", 5, 7);
    check_error("sqrt(1-2)", ErrorKind::Domain, "A negative number has no real square root", 5, 8);
    check_error("ln(0)", ErrorKind::Domain, "ln(x) needs x greater than 0", 3, 4);
    check_error("ln(-1)", ErrorKind::Domain, "ln(x) needs x greater than 0", 3, 5);
    check_error("log(0)", ErrorKind::Domain, "log(x) needs x greater than 0", 4, 5);
    check_error("log(-1)", ErrorKind::Domain, "log(x) needs x greater than 0", 4, 6);
    check_error("root(8, 2.5)", ErrorKind::Argument,
                "root(x, n) needs a whole number n of at least 1", 8, 11);
    check_error("root(8, 0)", ErrorKind::Argument,
                "root(x, n) needs a whole number n of at least 1", 8, 9);
    check_error("root(8, -3)", ErrorKind::Argument,
                "root(x, n) needs a whole number n of at least 1", 8, 10);
    check_error("root(-8, 2.5)", ErrorKind::Argument,
                "root(x, n) needs a whole number n of at least 1", 9, 12);
    // An even root of a negative number: the mark is on the whole call, as in N7.
    check_error("root(-16, 4)", ErrorKind::Domain, "root(x, n) with a negative x needs an odd n", 0,
                12);
    check_error("1+root(-8, 2)", ErrorKind::Domain, "root(x, n) with a negative x needs an odd n",
                2, 13);
    check_error("root(-8, 1e300)", ErrorKind::Domain, "root(x, n) with a negative x needs an odd n",
                0, 15);
    // An error inside an argument comes first.
    check_error("sqrt(1/0)", ErrorKind::DivideByZero, "Division by zero", 7, 8);
    // exp overflows like the operators (the mark is on the whole call) and underflows to 0.
    check_error("exp(1000)", ErrorKind::Overflow, "Overflow: the result is too large", 0, 9);
    check_error("2*exp(710)", ErrorKind::Overflow, "Overflow: the result is too large", 2, 10);
    CHECK(value_of("exp(-1000)") == 0);
}

TEST_CASE("sin, cos, tan and their inverses use the angle mode (N14-N17)") {
    constexpr AngleMode deg = AngleMode::Degrees;
    CHECK(value_of("sin(30)", deg) == 0.5);
    CHECK(value_of("sin(30)") == std::sin(30.0));  // radians
    CHECK(value_of("sin(pi/6)") == std::sin(std::numbers::pi / 6));
    CHECK(value_of("cos(90)", deg) == 0);
    CHECK(value_of("sin(180)", deg) == 0);
    CHECK(value_of("tan(45)", deg) == 1);
    CHECK(value_of("asin(1)", deg) == 90);
    CHECK(value_of("asin(1)") == std::numbers::pi / 2);
    CHECK(value_of("sin(pi)") == 0);
    CHECK(value_of("cos(pi/2)") == 0);
    CHECK(value_of("2*acos(0.5)", deg) == 120);
    // Never -0 (N6): sin(-180) is -0 before the last check.
    for (const char* text : {"sin(-180)", "tan(-180)", "atan(-0)", "asin(-0)"}) {
        INFO("input: " << text);
        CHECK_FALSE(std::signbit(value_of(text, deg)));
    }
    CHECK_FALSE(std::signbit(value_of("sin(-pi)")));
}

TEST_CASE("Domain errors of tan, asin and acos (N16, N17)") {
    constexpr AngleMode deg = AngleMode::Degrees;
    // The mark is on the argument, as for sqrt and ln.
    check_error("tan(90)", ErrorKind::Domain,
                "tan(x) is undefined when x is an odd multiple of 90 degrees", 4, 6, deg);
    check_error("tan(-270)", ErrorKind::Domain,
                "tan(x) is undefined when x is an odd multiple of 90 degrees", 4, 8, deg);
    check_error("tan(pi/2)", ErrorKind::Domain,
                "tan(x) is undefined when x is an odd multiple of pi/2", 4, 8);
    check_error("1+tan(3*pi/2)", ErrorKind::Domain,
                "tan(x) is undefined when x is an odd multiple of pi/2", 6, 12);
    // tan(90) in radians is fine, and so is tan(pi/2) in degrees.
    CHECK(value_of("tan(90)") == std::tan(90.0));
    CHECK_THAT(value_of("tan(pi/2)", deg),
               WithinULP(std::tan(std::numbers::pi / 2 * (std::numbers::pi / 180)), 2));
    check_error("asin(2)", ErrorKind::Domain, "asin(x) needs x from -1 to 1", 5, 6);
    check_error("asin(-1.0000000000000002)", ErrorKind::Domain, "asin(x) needs x from -1 to 1", 5,
                24, deg);
    check_error("acos(-1.5)", ErrorKind::Domain, "acos(x) needs x from -1 to 1", 5, 9);
    CHECK(value_of("acos(-1)", deg) == 180);
    CHECK(value_of("atan(1e300)", deg) == 90);  // atan has no domain error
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
    const Result<Statement> very_deep = parse(std::string(100000, '('), {});
    REQUIRE_FALSE(very_deep.has_value());
    CHECK(very_deep.error().kind == ErrorKind::Limit);

    // The parentheses of a function call count too.
    const auto calls = [](std::size_t depth) {
        std::string text;
        for (std::size_t i = 0; i < depth; ++i) text += "sqrt(";
        return text + "1" + std::string(depth, ')');
    };
    CHECK(value_of(calls(kMaxNestingDepth)) == 1);
    const Error calls_too_deep = error_of(calls(kMaxNestingDepth + 1));
    CHECK(calls_too_deep.kind == ErrorKind::Limit);
    CHECK(calls_too_deep.span.begin == kMaxNestingDepth * 5 + 4);  // the '(' over the limit
    std::string very_deep_calls;
    for (int i = 0; i < 100000; ++i) very_deep_calls += "sqrt(";
    const Result<Statement> deep_calls = parse(very_deep_calls, {});
    REQUIRE_FALSE(deep_calls.has_value());
    CHECK(deep_calls.error().kind == ErrorKind::Limit);

    // A left-out * before '(' counts like a written one: 2(2(1)) has two levels (R9).
    const auto times_nested = [](std::size_t depth) {
        std::string text;
        for (std::size_t i = 0; i < depth; ++i) text += "2(";
        return text + "1" + std::string(depth, ')');
    };
    CHECK(value_of(times_nested(kMaxNestingDepth)) ==
          std::ldexp(1.0, static_cast<int>(kMaxNestingDepth)));
    const Error times_too_deep = error_of(times_nested(kMaxNestingDepth + 1));
    CHECK(times_too_deep.kind == ErrorKind::Limit);
    CHECK(times_too_deep.span.begin == kMaxNestingDepth * 2 + 1);  // the '(' over the limit

    // A very long run of letters is one error, not a crash.
    const Result<Statement> letters = parse(std::string(100000, 'x'), {});
    REQUIRE_FALSE(letters.has_value());
    CHECK(letters.error().span.end == 100000);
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
    const Result<Statement> very_long = parse(chain(100000, "^1"), {});
    REQUIRE_FALSE(very_long.has_value());
    CHECK(very_long.error().kind == ErrorKind::Limit);

    // A left-out * counts too (R9): AAA has two. The error marks the operand after the one
    // that is too many.
    const Context ones{.variables = {{'A', 1}}};
    CHECK(value_of(std::string(kMaxOperators + 1, 'A'), ones) == 1);
    const Error too_many_left_out = error_of(std::string(kMaxOperators + 2, 'A'), ones);
    CHECK(too_many_left_out.kind == ErrorKind::Limit);
    CHECK(too_many_left_out.span.begin == kMaxOperators + 1);
    CHECK(too_many_left_out.span.end == kMaxOperators + 2);
    const Result<Statement> very_long_left_out = parse(std::string(100000, 'A'), ones.variables);
    REQUIRE_FALSE(very_long_left_out.has_value());
    CHECK(very_long_left_out.error().kind == ErrorKind::Limit);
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

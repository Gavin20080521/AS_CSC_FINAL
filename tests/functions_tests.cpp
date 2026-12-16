// Tests for the functions Y1 to Y9 and Y0 that the user defines (step 15): rules R12, S10, S11
// and N18 in docs/01-requirements.md, section 3.

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/ast.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/evaluator.hpp"
#include "calc/expr/functions.hpp"
#include "calc/expr/lexer.hpp"
#include "calc/expr/limits.hpp"
#include "calc/expr/parser.hpp"
#include "calc/expr/variables.hpp"

using namespace calc::expr;

namespace {

// The function whose text is `text`, which must be valid.
Function function(std::string_view text) {
    Result<Function> result = make_function(text);
    INFO("text: " << text);
    if (!result) FAIL("unexpected error: " << result.error().message);
    return std::move(*result);
}

// The functions with these digits and texts: {{'1', "x^2-2"}} is Y1=x^2-2.
Functions functions(const std::vector<std::pair<char, std::string>>& definitions) {
    Functions all;
    for (const auto& [digit, text] : definitions) all[digit] = function(text);
    return all;
}

// The text of a function, fully parenthesized as its tree is: "((x ^ 2) - 2)".
std::string tree_of(std::string_view text) { return to_string(*function(text).body); }

double value_of(std::string_view line, const Context& context) {
    const Result<LineValue> result = evaluate_line(line, context);
    INFO("input: " << line);
    if (!result) FAIL("unexpected error: " << result.error().message);
    return result->value;
}

Error error_of(std::string_view line, const Context& context) {
    const Result<LineValue> result = evaluate_line(line, context);
    INFO("input: " << line);
    if (result) FAIL("expected an error, got " << result->value);
    return result.error();
}

// The error for the text of a function that is not valid.
Error text_error(std::string_view text) {
    const Result<Function> result = make_function(text);
    INFO("text: " << text);
    if (result) FAIL("expected an error");
    return result.error();
}

void check_error(const Error& error, ErrorKind kind, std::string_view message, std::size_t begin,
                 std::size_t end) {
    CHECK(error.kind == kind);
    CHECK(error.message == message);
    CHECK(error.span.begin == begin);
    CHECK(error.span.end == end);
}

// Checks an error in the line itself.
void check_line_error(std::string_view line, const Context& context, ErrorKind kind,
                      std::string_view message, std::size_t begin, std::size_t end) {
    INFO("input: " << line);
    const Error error = error_of(line, context);
    check_error(error, kind, message, begin, end);
    CHECK_FALSE(error.in_function.has_value());
}

// Checks an error in the text of the function `digit`, used with `x`. The span is a place in
// that text.
void check_function_error(std::string_view line, const Context& context, char digit, double x,
                          ErrorKind kind, std::string_view message, std::size_t begin,
                          std::size_t end) {
    INFO("input: " << line);
    const Error error = error_of(line, context);
    check_error(error, kind, message, begin, end);
    REQUIRE(error.in_function.has_value());
    CHECK(error.in_function->digit == digit);
    CHECK(error.in_function->x == x);
}

// `term` written `count` times with + between, such as "x+x+x".
std::string sum(std::string_view term, int count) {
    std::string text(term);
    for (int i = 1; i < count; ++i) text += std::format("+{}", term);
    return text;
}

}  // namespace

TEST_CASE("A definition is a function's name, = and a text (S10)") {
    struct Case {
        std::string_view line;
        char digit;
        std::string_view text;
        std::size_t text_begin;
    };
    const std::vector<Case> cases = {
        {"Y1=x^2-2", '1', "x^2-2", 3}, {"y9=x", '9', "x", 3},
        {"Y0=2x", '0', "2x", 3},       {" \tY1 =  x + 1 \t", '1', "x + 1", 8},
        {"Y1=x=2", '1', "x=2", 3},  // the text is not checked here
        {"Y1=", '1', "", 3},        // nothing after the =: deletes Y1
        {"Y1 = \t", '1', "", 6},
    };
    for (const Case& c : cases) {
        INFO("line: " << c.line);
        const std::optional<DefinitionLine> definition = find_definition(c.line);
        REQUIRE(definition.has_value());
        CHECK(definition->digit == c.digit);
        CHECK(definition->text == c.text);
        CHECK(definition->text_begin == c.text_begin);
    }
    // Everything else is a line to calculate, where the = is an error.
    for (const std::string_view line : {"", " ", "Y", "Y1", "Y1(2)", "Y=x", "Y12=x", "Y 1=x", "A=5",
                                        "=2", "1+2=", "2Y1=x", "Y1(x)=x^2", "Y1+=x"}) {
        INFO("line: " << line);
        CHECK_FALSE(find_definition(line).has_value());
    }
}

TEST_CASE("An = anywhere else is an error that says what it is for (S10)") {
    const std::string_view message =
        "Unexpected '=' (it only defines a function, as in Y1=x^2-2; to store a number, write "
        "5->A)";
    check_line_error("A=5", {}, ErrorKind::Syntax, message, 1, 2);
    check_line_error("1+2=", {}, ErrorKind::Syntax, message, 3, 4);
    check_line_error("Y1(x)=x^2", {}, ErrorKind::Syntax, message, 5, 6);
    check_error(text_error("x=2"), ErrorKind::Syntax, message, 1, 2);
}

TEST_CASE("The names of the functions (R12)") {
    // One token for Y or y and the digit right after it.
    const Result<std::vector<Token>> tokens = tokenize("2Y1(y0)");
    REQUIRE(tokens.has_value());
    REQUIRE(tokens->size() == 6);
    CHECK((*tokens)[1].kind == TokenKind::Function);
    CHECK((*tokens)[1].span.begin == 1);
    CHECK((*tokens)[1].span.end == 3);
    CHECK((*tokens)[3].kind == TokenKind::Function);

    // Without the digit, Y and y are letters like any others.
    CHECK(value_of("Y*y", {.variables = {{'Y', 2}, {'y', 5}}}) == 10);
    CHECK(value_of("Y(3)", {.variables = {{'Y', 2}}}) == 6);
    // There are ten functions: a second digit is an error.
    check_line_error("2Y12(3)", {}, ErrorKind::Syntax,
                     "Unknown function 'Y12' (the functions are Y1 to Y9 and Y0)", 1, 4);
    check_error(text_error("y01"), ErrorKind::Syntax,
                "Unknown function 'y01' (the functions are Y1 to Y9 and Y0)", 0, 3);

    // They are kept in the order of the Y= screen of a TI-84: Y0 comes last.
    std::string digits;
    for (const auto& [digit, f] : functions({{'0', "x"}, {'9', "x"}, {'1', "x"}, {'2', "x"}})) {
        digits += digit;
    }
    CHECK(digits == "1290");
}

TEST_CASE("The text of a function (S11)") {
    CHECK(tree_of("x^2-2") == "((x ^ 2) - 2)");
    // x and X are the same here (B1 of step 15), and so are Y1 and y1.
    CHECK(tree_of("X^2-2") == "((x ^ 2) - 2)");
    CHECK(tree_of("xX") == "(x * x)");
    // Y1 alone is Y1(x). With a ( after it, it is always a call.
    CHECK(tree_of("2Y1") == "(2 * Y1(x))");
    CHECK(tree_of("2*y1(x)") == "(2 * Y1(x))");
    CHECK(tree_of("Y1^2") == "(Y1(x) ^ 2)");
    CHECK(tree_of("-Y1") == "(-Y1(x))");
    CHECK(tree_of("Y1(x+1)-Y1 (3)") == "(Y1((x + 1)) - Y1(3))");
    CHECK(tree_of("Y2Y0") == "(Y2(x) * Y0(x))");
    CHECK(tree_of("Y1(Y2)") == "Y1(Y2(x))");
    // Every other letter is a variable, whether it has a value or not. A and a are two.
    CHECK(tree_of("A*x+a") == "((A * x) + a)");
    CHECK(tree_of("sn(x)") == "((s * n) * x)");
    CHECK(tree_of("E*x") == "(E * x)");
    // Built-in names are the same as in a line.
    CHECK(tree_of("2xsin(x)") == "((2 * x) * sin(x))");
    CHECK(tree_of("e^x") == "(e ^ x)");
    CHECK(tree_of("πx+Ans") == "((pi * x) + Ans)");
    // The text is kept as it is.
    CHECK(function("X ^ 2").text == "X ^ 2");
}

TEST_CASE("Mistakes in the text of a function are errors (S11)") {
    check_error(text_error("x^^2"), ErrorKind::Syntax, "Missing a number before '^'", 2, 3);
    check_error(text_error("x+"), ErrorKind::Syntax, "The expression is incomplete", 2, 2);
    check_error(text_error(""), ErrorKind::Syntax, "The expression is incomplete", 0, 0);
    check_error(text_error("x)"), ErrorKind::Syntax, "Unmatched ')'", 1, 2);
    check_error(text_error("x 2"), ErrorKind::Syntax,
                "Missing an operator before '2' (write * to multiply)", 2, 3);
    check_error(text_error("Y1()"), ErrorKind::Syntax,
                "Missing an argument: Y1 takes 1, as in Y1(2)", 3, 4);
    check_error(text_error("Y1(x, 2)"), ErrorKind::Syntax,
                "Too many arguments: Y1 takes 1, as in Y1(2)", 6, 7);
    check_error(text_error("sqrt x"), ErrorKind::Syntax, "Missing '(' after sqrt, as in sqrt(2)", 0,
                4);
    // -> and >Frac are about the result of a line.
    check_error(text_error("x->A"), ErrorKind::Syntax,
                "'->' cannot be part of a function: use it where the function is used, as in "
                "Y1(2)->A",
                1, 3);
    check_error(text_error("1/x>Frac"), ErrorKind::Syntax,
                "'>Frac' cannot be part of a function: use it where the function is used, as in "
                "Y1(2)>Frac",
                3, 8);
    // A built-in name with letters in the wrong case. One letter is a variable, also E.
    check_error(text_error("2Sin(x)"), ErrorKind::Syntax,
                "Unknown name 'Sin' (names are case-sensitive: did you mean 'sin'?)", 1, 4);
    check_error(text_error("xPI"), ErrorKind::Syntax,
                "Unknown name 'PI' (names are case-sensitive: did you mean 'pi'?)", 1, 3);
    check_error(text_error("EXP(x)"), ErrorKind::Syntax,
                "Unknown name 'EXP' (names are case-sensitive: did you mean 'exp'?)", 0, 3);
}

TEST_CASE("Y1(2) is the value of the text of Y1 with 2 for x (N18)") {
    const Context context{.variables = {{'x', 5}},
                          .functions = functions({{'1', "x^2-2"}, {'2', "2Y1"}, {'0', "x+1"}})};
    CHECK(value_of("Y1(2)", context) == 2);
    CHECK(value_of("Y1(-3)", context) == 7);
    CHECK(value_of("y1 (2)", context) == 2);
    CHECK(value_of("Y2(2)", context) == 4);
    CHECK(value_of("Y0(Y0(0))", context) == 2);
    // The argument is any expression; there, x is the variable.
    CHECK(value_of("Y1(1+2)", context) == 7);
    CHECK(value_of("Y1(x)", context) == 23);
    CHECK(value_of("Y1(Y1(3))", context) == 47);  // Y1 twice, but not a circular reference
    // A call is an operand like any other (R9, S6).
    CHECK(value_of("2Y1(3)", context) == 14);
    CHECK(value_of("Y1(3)^2", context) == 49);
    CHECK(value_of("Y1(2)Y2(3)-Y0(1)", context) == 26);
    CHECK(value_of("Y1(2)3", context) == 6);
    CHECK(value_of("-Y1(3)", context) == -7);
    // ... and the value can be stored, or shown as a fraction.
    const Result<LineValue> line = evaluate_line("Y1(2)->A>Frac", context);
    REQUIRE(line.has_value());
    CHECK(line->value == 2);
    CHECK(line->store_into == 'A');
    CHECK(line->as_fraction);
}

TEST_CASE("The rest of a function comes from the context when it is used (N18)") {
    Context context{.variables = {{'A', 3}, {'x', 100}},
                    .functions = functions({{'7', "A*x"}, {'3', "Ans+x"}, {'4', "sin(x)"}})};
    CHECK(value_of("Y7(2)", context) == 6);  // its x is 2, not the variable x
    context.variables['A'] = 4;
    CHECK(value_of("Y7(2)", context) == 8);
    context.ans = 10;
    CHECK(value_of("Y3(5)", context) == 15);
    CHECK(value_of("Y4(30)", context) == std::sin(30.0));
    context.angle_mode = AngleMode::Degrees;
    CHECK(value_of("Y4(30)", context) == 0.5);
    // Y8 needs Y9, which can be defined later.
    context.functions['8'] = function("2Y9");
    check_function_error("Y8(1)", context, '8', 1, ErrorKind::Syntax,
                         "Y9 is not defined (define it first, as in Y9=x^2)", 1, 3);
    context.functions['9'] = function("x+1");
    CHECK(value_of("Y8(1)", context) == 4);
}

TEST_CASE("A function in a line must be defined, and needs its parentheses (R12)") {
    const Context context{.functions = functions({{'1', "x^2-2"}})};
    check_line_error("Y2(2)", context, ErrorKind::Syntax,
                     "Y2 is not defined (define it first, as in Y2=x^2)", 0, 2);
    check_line_error("1+y2", context, ErrorKind::Syntax,
                     "Y2 is not defined (define it first, as in Y2=x^2)", 2, 4);
    // C1 of step 15: what Y1 alone is would depend on an x that the line does not show.
    const std::string_view no_parentheses =
        "Y1 = x^2-2 is a function: write Y1(2) for its value at x = 2";
    check_line_error("Y1", context, ErrorKind::Syntax, no_parentheses, 0, 2);
    check_line_error("2Y1+3", context, ErrorKind::Syntax, no_parentheses, 1, 3);
    check_line_error("Y1 2", context, ErrorKind::Syntax, no_parentheses, 0, 2);
    check_line_error("Y1()", context, ErrorKind::Syntax,
                     "Missing an argument: Y1 takes 1, as in Y1(2)", 3, 4);
    check_line_error("Y1(1, 2)", context, ErrorKind::Syntax,
                     "Too many arguments: Y1 takes 1, as in Y1(2)", 6, 7);
    check_line_error("5->y1", context, ErrorKind::Syntax,
                     "Cannot store into Y1: it is a function (define it with =, as in Y1=x^2)", 3,
                     5);
}

TEST_CASE("An error in a function says in which one, and for which x (N18)") {
    const Context context{
        .variables = {{'A', 1}},
        .functions = functions(
            {{'3', "1/x"}, {'4', "Y3(x-1)+1"}, {'5', "a*x"}, {'6', "x^400"}, {'7', "sn(x)"}})};
    check_function_error("Y3(0)", context, '3', 0, ErrorKind::DivideByZero, "Division by zero", 2,
                         3);
    // The innermost function: Y4(1) uses Y3(0).
    check_function_error("2+Y4(1)", context, '3', 0, ErrorKind::DivideByZero, "Division by zero", 2,
                         3);
    check_function_error("Y6(10)", context, '6', 10, ErrorKind::Overflow,
                         "Overflow: the result is too large", 0, 5);
    check_function_error("Y5(2)", context, '5', 2, ErrorKind::Syntax,
                         "Unknown name 'a' (names are case-sensitive: did you mean 'A'?)", 0, 1);
    check_function_error("Y7(2)", context, '7', 2, ErrorKind::Syntax, "Unknown name 's'", 0, 1);
    // An error in an argument is in the text that the argument is in.
    check_line_error("Y3(1/0)", context, ErrorKind::DivideByZero, "Division by zero", 5, 6);
    check_line_error("1/Y3(1)-1/(Y3(1)-1)", context, ErrorKind::DivideByZero, "Division by zero",
                     10, 19);
}

TEST_CASE("A function that uses itself is an error, when it is used (N18)") {
    const Context context{.functions = functions({{'4', "Y4(x)+1"},
                                                  {'5', "Y6(x)"},
                                                  {'6', "2Y5"},
                                                  {'1', "Y2"},
                                                  {'2', "Y3"},
                                                  {'3', "Y1(x+1)"},
                                                  {'7', "Y4(x)"}})};
    check_function_error("Y4(1)", context, '4', 1, ErrorKind::Circular,
                         "Circular reference: Y4 uses itself", 0, 5);
    check_function_error("Y5(1)", context, '6', 1, ErrorKind::Circular,
                         "Circular reference: Y5 uses Y6, which uses Y5", 1, 3);
    check_function_error("Y1(1)", context, '3', 1, ErrorKind::Circular,
                         "Circular reference: Y1 uses Y2, which uses Y3, which uses Y1", 0, 7);
    // Y7 is not part of the circle.
    check_function_error("Y7(1)", context, '4', 1, ErrorKind::Circular,
                         "Circular reference: Y4 uses itself", 0, 5);
}

TEST_CASE("A calculation can only use functions so often") {
    // Each function uses the one before it n times, so Y9 uses Y1 n^8 times.
    const auto chain = [](int n) {
        Functions all = functions({{'1', "x"}});
        for (char digit = '2'; digit <= '9'; ++digit) {
            all[digit] =
                function(sum(std::format("{}(x)", function_name(static_cast<char>(digit - 1))), n));
        }
        return Context{.functions = all};
    };
    CHECK(value_of("Y9(1)", chain(2)) == 256);
    CHECK(value_of("Y9(1)", chain(3)) == 6561);  // 9841 calls
    // 4^8 = 65536 calls of Y1 alone, and with 10, 10^8. The mark is in the line, not in the
    // function that happened to be one too many.
    const std::string_view message =
        "Too much to calculate: functions are used more than 10000 times";
    check_line_error("1+Y9(1)", chain(4), ErrorKind::Limit, message, 2, 7);
    check_line_error("Y9(1)", chain(10), ErrorKind::Limit, message, 0, 5);

    // The limit exactly, for the whole line: Y2 takes 100 calls (itself and 99 times Y1), so Y3
    // takes 9901, and 99 more make 10000. One more is too many.
    const Context context{
        .functions = functions({{'1', "x"}, {'2', sum("Y1(x)", 99)}, {'3', sum("Y2(x)", 99)}})};
    CHECK(value_of("Y3(1)+" + sum("Y1(1)", 99), context) == 9900);
    const std::string one_more = "Y3(1)+" + sum("Y1(1)", 100);
    check_line_error(one_more, context, ErrorKind::Limit, message, one_more.size() - 5,
                     one_more.size());
}

TEST_CASE("Functions inside each other can only be so deep") {
    // The last term of "x+x+...+x" is the first one read, so it is as many levels down as there
    // are terms. Y1 has `terms` of them; each other function has 200 levels, and the one before
    // it is at the lowest. The call in the line is one more level.
    const auto deep = [](int functions_used, int terms) {
        Functions all = functions({{'1', sum("x", terms)}});
        for (int i = 2; i <= functions_used; ++i) {
            const char digit = static_cast<char>('0' + i);
            all[digit] = function(
                std::format("{}+{}", function_name(static_cast<char>(digit - 1)), sum("x", 199)));
        }
        return Context{.functions = all};
    };
    const std::string_view message =
        "Too deeply nested: the functions that use each other have more than 1000 levels together";
    CHECK(value_of("Y5(1)", deep(5, 199)) == 995);  // 1 + 4 * 200 + 199 levels: the limit exactly
    check_line_error("Y5(1)", deep(5, 200), ErrorKind::Limit, message, 0, 5);
    // Far more levels, and the mark is in the line, not in the function that is too deep.
    check_line_error("2Y9(1)", deep(9, 200), ErrorKind::Limit, message, 1, 6);
}

TEST_CASE("The text of a function has the limits of a line") {
    const std::string longest(kMaxInputLength, ' ');
    CHECK(make_function("x" + longest.substr(1)).has_value());
    check_error(text_error("x" + longest), ErrorKind::Limit,
                "Input is too long: 1001 characters (the limit is 1000)", 1000, 1001);
    check_error(text_error(std::string(65, '(') + "x" + std::string(65, ')')), ErrorKind::Limit,
                "Too deeply nested: at most 64 levels of parentheses and minus signs", 64, 65);
    CHECK(make_function(sum("x", 257)).has_value());  // 256 operators
    CHECK(text_error(sum("x", 258)).message == "Too many operators: at most 256 in one expression");
}

TEST_CASE("The names in a function that have no value yet") {
    const auto undefined = [](std::string_view text) {
        return undefined_names(*function(text).body, {{'A', 1}}, functions({{'1', "x"}}));
    };
    using Names = std::vector<std::string>;
    CHECK(undefined("x^2+A*Y1+pi").empty());
    CHECK(undefined("a*x") == Names{"a"});
    CHECK(undefined("2Y2") == Names{"Y2"});
    // Each one once, in the order they are used first, also inside arguments.
    CHECK(undefined("sn(x)+Y2(B)-sqrt(Y0^n)/root(s,C)") == Names{"s", "n", "Y2", "B", "Y0", "C"});
}

TEST_CASE("The text of a definition, as :funcs shows it") {
    CHECK(function_name('0') == "Y0");
    CHECK(definition_text('1', function("X^2-2")) == "Y1 = X^2-2");
}

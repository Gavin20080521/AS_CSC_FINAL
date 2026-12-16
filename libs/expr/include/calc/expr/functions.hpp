#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/ast.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/variables.hpp"

namespace calc::expr {

// The functions of x that the user defines (step 15; rules R12, S10, S11 and N18 in
// docs/01-requirements.md): Y1 to Y9 and Y0, the ten of the Y= screen of a TI-84. Each one is
// known by its digit, a char from '0' to '9'.

// One function, such as Y1=x^2-2. Use make_function().
struct Function {
    std::string text;  // the expression after the =, as it was typed: "x^2-2"
    // The syntax tree of `text`, so that it is read only once, however often the function is
    // used. Copies of a Function share the tree, which nobody can change (const).
    std::shared_ptr<const Node> body;
};

// Reads the text of a function (S11). An error's span is a place in `text`. Which of its names
// have a value is not checked here (see undefined_names()).
Result<Function> make_function(std::string_view text);

// Puts '0' after '9': Y1 to Y9, then Y0, like the keys and the Y= screen of a TI-84.
struct FunctionOrder {
    bool operator()(char a, char b) const { return place(a) < place(b); }
    // 0 for '1', 8 for '9', and 9 for '0'.
    static constexpr int place(char digit) { return (digit - '1' + 10) % 10; }
};

// The functions that are defined, by their digit.
using Functions = std::map<char, Function, FunctionOrder>;

// Whether a function's name starts at the beginning of `text`: Y or y, then a digit (R12). The
// digit is text[1]. A second digit, as in "Y12", is up to the caller.
bool starts_with_function_name(std::string_view text);

// "Y1" for '1'.
std::string function_name(char digit);

// "Y1 = x^2-2": how a definition is shown.
std::string definition_text(char digit, const Function& function);

// The message for a use of a function that is not defined.
std::string undefined_function_message(char digit);

// A line that defines a function, such as "Y1=x^2-2", or deletes it, such as "Y1=" (S10).
struct DefinitionLine {
    char digit = 0;
    std::size_t text_begin = 0;  // where `text` starts in the line
    std::string_view text;       // what comes after the =, without the spaces around it
};

// Splits `line` at its = if it starts with a function's name and =. Otherwise std::nullopt:
// then it is a line to calculate, where an = is an error.
std::optional<DefinitionLine> find_definition(std::string_view line);

// The names in a function's tree that have no value yet, in the order they are first used: the
// variables that are not in `variables`, and the functions that are not in `functions`. For
// Y2=A*Y1 in a new session: {"A", "Y1"}.
std::vector<std::string> undefined_names(const Node& body, const Variables& variables,
                                         const Functions& functions);

}  // namespace calc::expr

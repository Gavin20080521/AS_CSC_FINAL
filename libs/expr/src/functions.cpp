#include "calc/expr/functions.hpp"

#include <algorithm>
#include <expected>
#include <format>
#include <utility>

#include "calc/expr/parser.hpp"
#include "decimal.hpp"

namespace calc::expr {
namespace {

constexpr std::string_view kSpaces = " \t";

// Adds the names without a value in `node` and below it to `names`, each one once.
void add_undefined_names(const Node& node, const Variables& variables, const Functions& functions,
                         std::vector<std::string>& names) {
    const auto add = [&names](const std::string& name) {
        if (std::ranges::find(names, name) == names.end()) names.push_back(name);
    };
    if (node.kind == NodeKind::Variable && !variables.contains(node.variable)) {
        add(std::string(1, node.variable));
    }
    if (node.kind == NodeKind::FunctionCall && !functions.contains(node.function)) {
        add(function_name(node.function));
    }
    if (node.left) add_undefined_names(*node.left, variables, functions, names);
    if (node.right) add_undefined_names(*node.right, variables, functions, names);
    for (const NodePtr& argument : node.arguments) {
        add_undefined_names(*argument, variables, functions, names);
    }
}

}  // namespace

Result<Function> make_function(std::string_view text) {
    if (Result<void> length = check_length(text); !length) return std::unexpected(length.error());
    Result<NodePtr> body = parse_function_text(text);
    if (!body) return std::unexpected(body.error());
    return Function{std::string(text), std::move(*body)};
}

bool starts_with_function_name(std::string_view text) {
    return text.size() >= 2 && (text[0] == 'Y' || text[0] == 'y') && detail::is_digit(text[1]);
}

std::string function_name(char digit) { return std::format("Y{}", digit); }

std::string definition_text(char digit, const Function& function) {
    return std::format("{} = {}", function_name(digit), function.text);
}

std::string undefined_function_message(char digit) {
    const std::string name = function_name(digit);
    return std::format("{} is not defined (define it first, as in {}=x^2)", name, name);
}

std::optional<DefinitionLine> find_definition(std::string_view line) {
    const std::size_t name = line.find_first_not_of(kSpaces);
    if (name == std::string_view::npos || !starts_with_function_name(line.substr(name))) {
        return std::nullopt;
    }
    // Not "Y12=x": after Y and one digit, only spaces can come before the =.
    const std::size_t equals = line.find_first_not_of(kSpaces, name + 2);
    if (equals == std::string_view::npos || line[equals] != '=') return std::nullopt;

    DefinitionLine definition{line[name + 1], line.size(), {}};
    const std::size_t begin = line.find_first_not_of(kSpaces, equals + 1);
    if (begin == std::string_view::npos) return definition;  // nothing after the =
    const std::size_t end = line.find_last_not_of(kSpaces) + 1;
    definition.text_begin = begin;
    definition.text = line.substr(begin, end - begin);
    return definition;
}

std::vector<std::string> undefined_names(const Node& body, const Variables& variables,
                                         const Functions& functions) {
    std::vector<std::string> names;
    add_undefined_names(body, variables, functions, names);
    return names;
}

}  // namespace calc::expr

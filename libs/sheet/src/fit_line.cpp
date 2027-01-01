#include "fit_line.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string_view>
#include <utility>

#include "calc/expr/utf8.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/stats/fit.hpp"
#include "list_names.hpp"
#include "names.hpp"
#include "symbols.hpp"

namespace calc::sheet {
namespace {

bool is_word(const Token& token) { return token.kind == TokenKind::Word; }
bool is_word(const Token& token, std::string_view text) {
    return is_word(token) && token.text == text;
}

// The place of the first = or ~, or of the End.
std::size_t sign_in(std::span<const Token> tokens) {
    return std::min(first_sign(tokens, TokenKind::Equals), first_sign(tokens, TokenKind::Tilde));
}

// Whether a name is one letter, maybe with digits after it: a, θ, k1.
bool is_one_letter(std::string_view name) {
    const NameParts parts = parts_of_name(name);
    if (!parts.greek.empty()) return true;
    return !name.empty() && expr::decode_utf8(name, 0).length == parts.main.size();
}

bool is_small(char c) { return c >= 'a' && c <= 'z'; }
bool is_letter(char c) { return is_small(c) || (c >= 'A' && c <= 'Z'); }

// Whether the expression has the power of a variable called `name`, and the exponent of one is, or
// is not, a plain number.
bool has_power(const Expression& e, std::string_view name, bool of_number) {
    if (e.kind == Kind::Power && e.parts[0]->kind == Kind::Variable && e.parts[0]->name == name) {
        const Uses uses = uses_of(*e.parts[1]);
        if ((!uses.parameter && uses.variables.empty()) == of_number) return true;
    }
    return std::ranges::any_of(
        e.parts, [&](const ExpressionPtr& part) { return has_power(*part, name, of_number); });
}

// Whether something that is called, maybe with ' after it, is a function of `names`.
bool is_function(const Names& names, std::string_view called) {
    return names.functions.contains(split_derivative_name(called).function);
}

class FitReader {
  public:
    FitReader(std::string_view text, std::size_t line, const Names& names,
              const std::vector<std::string>& functions, std::span<const TableNames> tables)
        : line_(line), names_(&names), functions_(&functions), tables_(tables) {
        Tokens read = tokenize(text);
        const std::size_t sign = sign_in(read.tokens);
        if (sign + 1 == read.tokens.size()) return;
        tilde_ = read.tokens[sign].kind == TokenKind::Tilde;
        const auto middle = read.tokens.begin() + static_cast<std::ptrdiff_t>(sign);
        left_.assign(read.tokens.begin(), middle);
        left_.push_back({TokenKind::End});
        right_.assign(middle + 1, read.tokens.end());
        problem_ = std::move(read.problem);
    }

    std::optional<FitLine> read() const {
        if (left_.size() < 2) return std::nullopt;
        std::vector<std::size_t> order;  // the nearest one above first
        for (std::size_t t = tables_.size(); t-- > 0;) {
            if (tables_[t].line < line_) order.push_back(t);
        }
        for (std::size_t t = 0; t < tables_.size(); ++t) {
            if (tables_[t].line >= line_) order.push_back(t);
        }
        std::optional<FitLine> first;
        for (const std::size_t t : order) {
            if (tables_[t].columns.empty()) continue;
            Reading reading{
                .table = &tables_[t],
                .fit = {.table = t, .left_tokens = left_, .right_tokens = right_, .tilde = tilde_}};
            if (!read_left(reading) || !read_right(reading)) continue;
            if (reading.uses_column_right) return std::move(reading.fit);
            if (!first || (first->problem && !reading.fit.problem)) first = std::move(reading.fit);
        }
        return first;
    }

  private:
    struct Reading {
        const TableNames* table = nullptr;
        FitLine fit{};
        std::string own{};                 // v in v = …, or "" if the left side is a formula
        std::string other_axis{};          // t in v(t) = …, if it is not the first column
        std::vector<std::size_t> left{};   // the columns on the left
        std::optional<Problem> problem{};  // with the left side
        bool uses_column_right = false;
    };

    bool is_on_right(std::string_view name, bool called) const {
        for (std::size_t k = 0; k + 1 < right_.size(); ++k) {
            const TokenKind behind = right_[k + 1].kind;
            const bool call = behind == TokenKind::Open || behind == TokenKind::Prime;
            if (is_word(right_[k], name) && (call || !called)) return true;
        }
        return false;
    }

    // Reads what is before the =. Returns whether that is about the columns of the table.
    bool read_left(Reading& reading) const {
        const TableNames& table = *reading.table;
        FitLine& fit = reading.fit;
        fit.parameter = table.axis();
        fit.names = *names_;
        fit.names.y = false;
        for (const std::string& function : *functions_) {
            if (is_on_right(function, true)) fit.names.functions.insert(function);
        }
        for (const TableNames::Column& column : table.columns) {
            fit.names.variables.insert(column.name);
        }
        fit.nameless = nameless_columns(table, fit.names);

        const bool alone = left_.size() == 2 && is_word(left_[0]);
        const bool call = left_.size() == 5 && is_word(left_[0]) &&
                          left_[1].kind == TokenKind::Open && is_word(left_[2]) &&
                          left_[3].kind == TokenKind::Close;
        fit.called = call && left_[2].text == table.axis();
        if (alone || call) fit.left_column = table.find(left_[0].text);
        if (call && fit.left_column.value_or(0) == 0) return false;  // f(x) = … defines f
        if (call && !fit.called) {
            const std::string& name = left_[2].text;
            reading.other_axis = name;
            reading.problem = {
                .message = std::format("{} is not {} column of this table", shown_name(name),
                                       table.find(name) ? "the first" : "a"),
                .unfinished = true,
                .from = place(left_[2].from),
                .to = place(left_[2].to),
                .instead = axis_text(table)};
        }
        if (fit.left_column) {
            reading.own = left_[0].text;
            reading.left = {*fit.left_column};
            const Kind kind = *fit.left_column == 0 ? Kind::Parameter : Kind::Variable;
            fit.left = std::make_shared<const Expression>(Expression{.kind = kind,
                                                                     .from = place(left_[0].from),
                                                                     .to = place(left_[0].to),
                                                                     .name = reading.own});
            return true;
        }

        const auto expression = read_expression(left_, fit.names, fit.parameter);
        if (!expression) return false;
        if (const auto* const column = column_with_formula(**expression, fit.nameless)) {
            fit.left = column_at(**expression, *column);
            fit.left_column = column->column;
            reading.left = {column->column};
            return true;
        }
        const auto left = with_own_lists(with_columns(*expression, fit.nameless), fit);
        if (!left) return false;
        fit.left = *left;
        const Uses uses = uses_of(*fit.left);
        if (uses.ans || uses.integral) return false;
        for (const std::string& name : uses.functions) {
            if (!is_function(fit.names, name)) return false;
        }
        // Beside a table of t and y, 2x + y = 5 is a line in the graph, as it is without the table.
        if (std::ranges::contains(uses.variables, "x") && !fit.names.variables.contains("x")) {
            return false;
        }
        for (const std::string& name : uses.variables) {
            if (fit.names.variables.contains(name)) continue;
            reading.problem = unknown_on_left(*fit.left, name, table);
            break;
        }
        reading.left = columns_in(uses, table);
        return !reading.left.empty();
    }

    // P V = k, where the columns are p and V, or a v = t.
    Problem unknown_on_left(const Expression& left, const std::string& name,
                            const TableNames& table) const {
        const Expression* const found = find_variable(left, name);
        Problem problem{.unfinished = true, .from = found->from, .to = found->to};
        const auto same_letter = [&name](const TableNames::Column& column) {
            return column.name.size() == name.size() && is_letter(name[0]) &&
                   (column.name[0] ^ name[0]) == ('a' ^ 'A') &&
                   column.name.substr(1) == name.substr(1);
        };
        const auto column = std::ranges::find_if(table.columns, same_letter);
        if (column != table.columns.end()) {
            problem.message = shown_name(name) + " is not a column of this table";
            problem.instead = column->name;
        } else {
            problem.message = std::format("{} has no value. A letter to look for goes after the {}",
                                          shown_name(name), tilde_ ? "~" : "=");
        }
        return problem;
    }

    // What a formula calls the first column.
    static std::string axis_text(const TableNames& table) {
        const TableNames::Column& axis = table.columns[0];
        return is_nameless_column(axis.name) ? "(" + axis.formula + ")" : axis.name;
    }

    static std::uint16_t place(std::size_t at) { return static_cast<std::uint16_t>(at); }

    // The t of mean(t) is all of a column, and not its number in a row (list_names.hpp).
    std::expected<ExpressionPtr, Problem> with_own_lists(const ExpressionPtr& e,
                                                         const FitLine& fit) const {
        return with_lists(e, {.tables = tables_, .names = names_, .line = line_, .own = fit.table});
    }

    static std::vector<std::size_t> columns_in(const Uses& uses, const TableNames& table) {
        std::vector<std::size_t> columns;
        if (uses.parameter) columns.push_back(0);
        for (const std::string& name : uses.variables) {
            if (const auto column = table.find(name)) columns.push_back(*column);
        }
        return columns;
    }

    // Reads what is after the =, and finds the letters. Returns whether the line is a fit.
    bool read_right(Reading& reading) const {
        const TableNames& table = *reading.table;
        FitLine& fit = reading.fit;
        Names& names = fit.names;
        // Where T is on the left, the Ta of T = Ta + … is one name, and not T times a.
        if (!reading.own.empty()) names.variables.erase(reading.own);
        const std::string parameter = reading.own == fit.parameter ? "" : fit.parameter;
        if (std::ranges::contains(*functions_, reading.own) &&
            !names_->functions.contains(reading.own)) {
            names.functions.erase(reading.own);
        }

        std::vector<std::string> letters;
        Uses uses;
        ExpressionPtr right;
        while (true) {
            const auto expression = read_expression(right_, names, parameter);
            if (!expression || problem_) {
                return keep_problem(reading, problem_ ? *problem_ : expression.error(), parameter);
            }
            const auto listed = with_own_lists(with_columns(*expression, fit.nameless), fit);
            if (!listed) return keep_problem(reading, listed.error(), parameter);
            right = *listed;
            uses = uses_of(*right);
            std::size_t more = 0;
            const auto add = [&](std::string letter) {
                if (names.variables.insert(letter).second) {
                    letters.push_back(std::move(letter));
                    ++more;
                }
            };
            for (const std::string& name : uses.variables) {
                if (names.variables.contains(name) || is_strange(name, reading)) continue;
                if (names.functions.contains(name)) {  // a column of another table has that name
                    const Expression* const found = find_variable(*right, name);
                    Problem problem{
                        .message = std::format("{0} is a function: write {0}(2)", shown_name(name)),
                        .from = found->from,
                        .to = found->to};
                    return keep_problem(reading, std::move(problem), parameter);
                }
                if (is_product(*right, name)) {  // a b^x, typed as ab^x
                    add(name.substr(0, 1));
                    add(name.substr(1));
                } else {
                    add(name);
                }
            }
            for (const std::string& name : uses.functions) {  // a(x - h)^2
                if (!is_function(names, name) && is_one_letter(name) && name != reading.own) {
                    add(name);
                }
            }
            if (more == 0) break;
        }
        if (!reading.own.empty()) names.variables.insert(reading.own);  // the left side needs it

        for (const std::string& name : uses.variables) {
            if (std::ranges::contains(letters, name)) fit.letters.push_back(name);
        }
        // Beside a table of r and v, v(t) = 3t says what the function v is.
        if (!reading.other_axis.empty() &&
            std::ranges::all_of(fit.letters, [&reading](const std::string& letter) {
                return letter == reading.other_axis;
            })) {
            return false;
        }
        const std::vector<std::size_t> columns = columns_in(uses, table);
        reading.uses_column_right = !columns.empty();
        std::vector<std::size_t> others;  // the columns besides the first
        using Columns = std::vector<std::size_t>;
        for (const Columns* const side : std::array<const Columns*, 2>{&reading.left, &columns}) {
            for (const std::size_t column : *side) {
                if (column > 0 && !std::ranges::contains(others, column)) others.push_back(column);
            }
        }
        if (fit.left_column.value_or(0) > 0) {
            fit.target = fit.left_column;
        } else if (others.size() == 1) {
            fit.target = others.front();
        }

        fit.problem = reading.problem ? reading.problem : problem_with(reading, *right, uses);
        const bool on_both_sides =
            !reading.own.empty() && std::ranges::contains(uses.variables, reading.own);
        if (!tilde_) {
            if (others.empty()) return false;
            if (fit.letters.empty() && !reading.problem && !on_both_sides &&
                (fit.problem || !is_about_table(reading, uses))) {
                return false;
            }
        }
        if (fit.problem) {
            fit.left = nullptr;
            reading.uses_column_right = false;
        } else {
            fit.right = std::move(right);
        }
        return true;
    }

    // While a line is typed, its right side cannot always be read. It is a fit then too, if it has
    // a column or a name without a value: so its letters look the same all the time.
    bool keep_problem(Reading& reading, Problem problem, std::string_view parameter) const {
        FitLine& fit = reading.fit;
        if (!reading.other_axis.empty()) return false;
        const bool nothing = right_.size() == 1 && !problem_;
        const auto is_unknown = [&](const Symbol& symbol) {
            if (!is_word(symbol.token)) return false;
            if (symbol.meaning == Meaning::Unknown) return !is_strange(symbol.token.text, reading);
            return symbol.meaning == Meaning::Parameter ||
                   (symbol.meaning == Meaning::Variable && reading.table->find(symbol.token.text));
        };
        if (!tilde_ &&
            (nothing || fit.left_column.value_or(1) == 0 ||
             !std::ranges::any_of(symbols_of(right_, fit.names, parameter), is_unknown))) {
            return false;
        }
        if (nothing) {
            problem = {
                .message = "Something is missing after ~", .unfinished = true, .can_wait = true};
        }
        if (!reading.own.empty()) fit.names.variables.insert(reading.own);
        if (fit.left_column.value_or(0) > 0) fit.target = fit.left_column;
        fit.left = nullptr;
        fit.problem = std::move(problem);
        return true;
    }

    // x and y are the axes, so they are no letters to look for. Nor is a column on both sides.
    static bool is_strange(const std::string& name, const Reading& reading) {
        return name == "x" || name == "y" || name == reading.own;
    }

    // Whether the ab of ab^x is a times b. The Ta of Ta^4 is not.
    static bool is_product(const Expression& right, const std::string& name) {
        if (name.size() != 2 || !is_letter(name[0]) || !is_letter(name[1])) return false;
        return has_power(right, name, false) ||
               (is_small(name[0]) && is_small(name[1]) && has_power(right, name, true));
    }

    // What is wrong with the right side of a line that fits a formula to the table.
    std::optional<Problem> problem_with(const Reading& reading, const Expression& right,
                                        const Uses& uses) const {
        const FitLine& fit = reading.fit;
        if (uses.integral) return Problem{.message = "An integral cannot be used in a fit yet"};
        if (uses.ans) return Problem{.message = "Ans cannot be used in a fit"};
        for (const std::string& name : uses.functions) {
            if (is_function(fit.names, name)) continue;
            if (is_curve_of_y(split_derivative_name(name).function)) {
                return Problem{.message = shown_function(name) + " cannot be used in a fit"};
            }
            const std::string shown = shown_name(split_derivative_name(name).function);
            return Problem{.message = std::format(
                               "{0} is not defined. Write {0}(x) = … on another line", shown),
                           .unfinished = true};
        }
        for (const std::string& name : uses.variables) {
            const Expression* const found = find_variable(right, name);
            Problem problem{.unfinished = true, .from = found->from, .to = found->to};
            if (name == reading.own) {
                problem.message = shown_name(name) + " is on both sides, so nothing can be found";
                problem.can_wait = true;  // the v of v = v0 + a t is there first
                return problem;
            }
            if (is_strange(name, reading) && !fit.names.variables.contains(name)) {
                problem.message = name + " is not a column of this table";
                if (reading.table->axis() != reading.own) {
                    problem.instead = axis_text(*reading.table);
                }
                return problem;
            }
            if (is_power_of_column(name, reading, uses)) {
                problem.message = shown_name(name) + " is not defined";
                problem.instead = name.substr(0, name.size() - 1) + "^" + name.back();
                return problem;
            }
        }
        if (fit.letters.size() > stats::kMostUnknowns) {
            return Problem{.message = std::format("A fit can look for {} numbers at most",
                                                  stats::kMostUnknowns)};
        }
        return std::nullopt;
    }

    // The x2 of a x2 + b x, where x is a column, but not that of a (x - x1) (x - x2).
    static bool is_power_of_column(const std::string& name, const Reading& reading,
                                   const Uses& uses) {
        if (!std::ranges::contains(reading.fit.letters, name)) return false;
        const char digit = name.back();
        const std::string letter = name.substr(0, name.size() - 1);
        if (digit < '2' || digit > '9' || !reading.table->find(letter)) return false;
        return std::ranges::none_of(uses.variables, [&](const std::string& other) {
            return other != name && other.size() == name.size() && other.starts_with(letter);
        });
    }

    // Whether a line without letters to look for is about the table all the same: v = 2t uses a t
    // that only the table has. y = a x + 1, where a has a value, is a curve in any sheet; but
    // beside points it shows how well it fits them, while somebody moves the slider of a.
    bool is_about_table(const Reading& reading, const Uses& right) const {
        const std::string_view axis =
            reading.fit.called ? std::string_view(reading.fit.parameter) : "x";
        std::vector<std::size_t> columns = columns_in(right, *reading.table);
        if (reading.own.empty()) {
            columns.insert(columns.end(), reading.left.begin(), reading.left.end());
        }
        const bool only_there = std::ranges::any_of(columns, [&](std::size_t column) {
            const std::string& name = reading.table->columns[column].name;
            return name != axis && !names_->variables.contains(name);
        });
        const bool is_curve = reading.fit.called || reading.own == "y";
        const bool has_slider = std::ranges::any_of(
            right.variables, [&](const std::string& name) { return !reading.table->find(name); });
        return only_there || (is_curve && has_slider);
    }

    std::size_t line_;
    const Names* names_;
    const std::vector<std::string>* functions_;
    std::span<const TableNames> tables_;
    bool tilde_ = false;
    std::vector<Token> left_;  // each ends with End
    std::vector<Token> right_;
    std::optional<Problem> problem_;  // with one of the signs
};

}  // namespace

bool can_be_fit(std::span<const Token> tokens, std::span<const TableNames> tables) {
    const std::span<const Token> left = tokens.first(sign_in(tokens));
    if (left.empty() || left.size() + 1 == tokens.size()) return false;
    const auto is_there = [&left](std::string_view name) {
        return std::ranges::any_of(left, [name](const Token& token) {
            return is_word(token) && token.text.contains(name);
        });
    };
    return std::ranges::any_of(tables, [&](const TableNames& table) {
        return std::ranges::any_of(table.columns, [&](const TableNames::Column& column) {
            if (!is_nameless_column(column.name)) return is_there(column.name);
            const std::vector<Token> formula = tokenize(column.formula).tokens;
            return std::ranges::any_of(formula, [&](const Token& token) {
                return is_word(token) && is_there(token.text);
            });
        });
    });
}

std::optional<FitLine> read_fit_line(std::string_view text, std::size_t line, const Names& names,
                                     const std::vector<std::string>& functions,
                                     std::span<const TableNames> tables) {
    return FitReader(text, line, names, functions, tables).read();
}

}  // namespace calc::sheet

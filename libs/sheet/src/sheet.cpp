#include "calc/sheet/sheet.hpp"

#include <algorithm>
#include <format>
#include <limits>
#include <map>
#include <span>
#include <string_view>
#include <utility>

#include "calc/expr/display.hpp"
#include "calc/expr/limits.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/exact.hpp"
#include "calc/sheet/reader.hpp"

namespace calc::sheet {
namespace {

// "a", "a and b" or "a, b and c".
std::string listed(const std::vector<std::string>& names) {
    std::string text;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i > 0) text += i + 1 == names.size() ? " and " : ", ";
        text += names[i];
    }
    return text;
}

// Lines can need each other one after the other, which is recursive, so a sheet has a limit.
constexpr std::size_t kMaxLines = 1000;

// Whether a number in the expression is written with a decimal point or an exponent, as 2.5 and
// 2e5 are: then its results are decimals (docs/07-mac-app.md, section 3, step 20).
bool has_decimal(const Expression& expression) {
    if (expression.kind == Kind::Number &&
        expression.name.find_first_of(".eE") != std::string::npos) {
        return true;
    }
    return std::ranges::any_of(expression.parts,
                               [](const ExpressionPtr& part) { return has_decimal(*part); });
}

// 3 or -3, as it was typed.
bool is_plain_number(const Expression& expression) {
    if (expression.kind == Kind::Negate) return expression.parts[0]->kind == Kind::Number;
    return expression.kind == Kind::Number;
}

// Reads and calculates the lines of a sheet, in three rounds: what each line defines; what it
// calculates, which can only be read when all the names are known; and the results, in the order in
// which the lines need each other.
class Calculation {
  public:
    Calculation(const std::vector<std::string>& texts, expr::AngleMode angle_mode)
        : angle_mode_(angle_mode),
          curves_(texts.size()),
          work_(texts.size()),
          ans_line_(texts.size(), 0) {
        for (const std::string& text : texts) lines_.push_back({.text = text});
        for (std::size_t i = kMaxLines; i < lines_.size(); ++i)
            wrong(i, "There are too many lines");
        const std::size_t count = std::min(lines_.size(), kMaxLines);
        for (std::size_t i = 0; i < count; ++i) read_left_side(i);
        for (std::size_t i = 0; i < count; ++i) read_right_side(i);
        for (std::size_t i = 0; i < count; ++i) calculate(i);
    }

    std::vector<Line> take_lines() { return std::move(lines_); }
    std::vector<Prepared> take_curves() { return std::move(curves_); }

  private:
    enum class State { New, Active, Done };
    struct Work {
        // What the line calculates: all of it, or what is after the =. Empty if there is nothing
        // to calculate, because the line is empty or wrong.
        std::vector<Token> tokens{};
        std::string parameter = "x";
        bool starts_with_y = false;  // y = x^2
        ExpressionPtr expression{};
        State state = State::New;
    };

    // ---- First round: what is before the = ----

    void read_left_side(std::size_t i) {
        Line& line = lines_[i];
        Work& work = work_[i];
        if (line.text.size() > expr::kMaxInputLength) return wrong(i, "This line is too long");
        Tokens read = tokenize(line.text);
        std::vector<Token>& tokens = read.tokens;
        const auto equals = std::ranges::find(tokens, TokenKind::Equals, &Token::kind);
        if (equals == tokens.end()) {
            if (read.problem) return set_problem(i, *read.problem);
            if (tokens.size() == 1) return;  // an empty line
            line.kind = LineKind::Number;    // or a curve, if there is an x in it
            work.tokens = std::move(tokens);
            return;
        }

        const std::span<const Token> left(tokens.begin(), equals);
        const bool nothing_after = tokens.end() - equals == 2 && !read.problem;
        if (!define(i, left)) {
            if (line.kind == LineKind::Wrong) return;
            // Many people end a calculation with =, as in 2+3=.
            if (!nothing_after || left.empty()) {
                if (std::ranges::contains(left, TokenKind::Comma, &Token::kind)) {
                    return wrong(i, "A function can only have one value yet, as in f(x) = x^2");
                }
                return wrong(i,
                             "Equations cannot be solved yet. Before = there can be a name, as "
                             "in a = 3 or f(x) = x^2");
            }
            line.kind = LineKind::Number;
            tokens.erase(equals);
            work.tokens = std::move(tokens);
            return;
        }
        // From here on the name is defined, even if it has no value.
        if (read.problem) return set_problem(i, *read.problem);
        work.tokens.assign(equals + 1, tokens.end());
    }

    // Reads what is before the =: a, f(x) or y. Returns false if it is none of them, or if the
    // line is wrong.
    bool define(std::size_t i, std::span<const Token> left) {
        const bool function = left.size() == 4 && left[1].kind == TokenKind::Open &&
                              left[2].kind == TokenKind::Word && left[3].kind == TokenKind::Close;
        if (left.size() >= 2 && left[0].kind == TokenKind::Word &&
            left[1].kind == TokenKind::Prime) {
            wrong(i, std::format("{}' is the derivative of {}, so it cannot be defined",
                                 left[0].text, left[0].text));
            return false;
        }
        if (left.empty() || left[0].kind != TokenKind::Word || !(function || left.size() == 1)) {
            return false;
        }
        Line& line = lines_[i];
        const std::string& name = left[0].text;
        if (function) {
            work_[i].parameter = left[2].text;
            if (find_known_name(left[2].text)) {
                wrong(i, std::format("{} already has a meaning. Use another letter, as in {}(x)",
                                     left[2].text, name));
                return false;
            }
        }
        if (name == "y") {
            line.kind = LineKind::Curve;
            work_[i].starts_with_y = true;
            return true;
        }
        if (name == "x") {
            wrong(i, function ? "x is the horizontal axis. Use another name for the function"
                              : "A line such as x = 2 cannot be drawn yet");
            return false;
        }
        if (find_known_name(name)) {
            wrong(i, std::format("{} already has a meaning, so it cannot be defined", name));
            return false;
        }
        const auto [defined, is_new] = defined_in_.emplace(name, i);
        if (!is_new) {
            wrong(i, std::format("{} is already defined in another line", name));
            return false;
        }
        line.name = name;
        line.kind = function ? LineKind::Function : LineKind::Variable;
        (function ? names_.functions : names_.variables).insert(name);
        return true;
    }

    // ---- Second round: the expressions ----

    void read_right_side(std::size_t i) {
        Work& work = work_[i];
        if (work.tokens.empty()) return;
        Line& line = lines_[i];
        if (line.kind == LineKind::Number && goes_on(work.tokens.front().kind)) {
            work.tokens.insert(work.tokens.begin(), {TokenKind::Word, "Ans"});
        }
        const auto expression = read_expression(work.tokens, names_, work.parameter);
        if (!expression) return set_problem(i, expression.error());
        work.expression = *expression;
        if (line.kind == LineKind::Number && uses_of(**expression).parameter) {
            line.kind = LineKind::Curve;
        }
        line.formula = formula_of_line(i);
    }

    // Whether a line that starts with this goes on from the result above. Not so with -: -2 is a
    // number.
    static bool goes_on(TokenKind kind) {
        return kind == TokenKind::Plus || kind == TokenKind::Times || kind == TokenKind::Divide ||
               kind == TokenKind::Caret;
    }

    Formula formula_of_line(std::size_t i) const {
        const Line& line = lines_[i];
        std::vector<Formula> parts;
        if (work_[i].starts_with_y) parts.push_back(name_formula("y"));
        if (!line.name.empty()) parts.push_back(name_formula(line.name));
        if (line.kind == LineKind::Function) {
            parts.push_back(parentheses(name_formula(work_[i].parameter)));
        }
        if (!parts.empty()) parts.push_back(sign("="));
        parts.push_back(formula_of(*work_[i].expression));
        return row(std::move(parts));
    }

    // ---- Third round: the results ----

    // Calculates line `i`, after the lines that it needs.
    void calculate(std::size_t i) {
        Work& work = work_[i];
        if (work.state == State::Active) return report_circle(i);
        if (work.state == State::Done || !work.expression) return;
        work.state = State::Active;
        active_.push_back(i);
        if (fill_in(i)) find_result(i);
        active_.pop_back();
        work.state = State::Done;
    }

    // Finds the values of all the names in line `i`. Returns false if one has none; then the line
    // says so.
    bool fill_in(std::size_t i) {
        const Uses uses = uses_of(*work_[i].expression);
        if (lines_[i].kind == LineKind::Variable && uses.parameter) {
            wrong(i, std::format("For a function, write {}(x) = …", lines_[i].name));
            return false;
        }
        std::vector<std::string> undefined;
        for (const std::string& name : uses.variables) {
            if (!names_.variables.contains(name)) undefined.push_back(name);
        }
        const auto defined = [this](const std::string& name) {  // f' is defined with f
            return names_.functions.contains(split_derivative_name(name).function);
        };
        const bool only_variables = std::ranges::all_of(uses.functions, defined);
        if (!only_variables) {
            for (const std::string& name : uses.functions) {
                const std::string function(split_derivative_name(name).function);
                if (!defined(name) && !std::ranges::contains(undefined, function)) {
                    undefined.push_back(function);
                }
            }
        }
        if (!undefined.empty()) {
            set_problem(i, {not_defined(undefined), true});
            if (only_variables && std::ranges::none_of(undefined, cannot_be_defined)) {
                lines_[i].missing = std::move(undefined);
            }
            return false;
        }
        for (const std::string& name : uses.variables) {
            if (!need(i, defined_in_.find(name)->second, name)) return false;
        }
        for (const std::string& name : uses.functions) {
            if (split_derivative_name(name).order > 0) {
                if (!derive(i, name)) return false;
            } else if (!need(i, defined_in_.find(name)->second, name)) {
                return false;
            }
        }
        return !uses.ans || find_ans(i);
    }

    // Makes f' (or f'', and so on), which line `i` uses: the derivative of f as it is prepared, so
    // that it can be calculated. Returns false if there is none; then line `i` says why.
    bool derive(std::size_t i, const std::string& name) {
        const DerivativeName split = split_derivative_name(name);
        const std::string function(split.function);
        if (!need(i, defined_in_.find(function)->second, function)) return false;
        if (values_.functions.contains(name)) return true;
        const std::string previous = name.substr(0, name.size() - 1);
        if (split.order > 1 && !derive(i, previous)) return false;
        const std::optional<ExpressionPtr> found =
            derivative(values_.functions.find(previous)->second.expression, angle_mode_);
        Prepared prepared = found ? measure(*found) : Prepared{};
        if (!found || prepared.steps > kMaxSteps || prepared.depth > kMaxDepth) {
            wrong(i, std::format("The derivative of {} takes too long to calculate", function));
            return false;
        }
        values_.functions.emplace(name, std::move(prepared));
        return true;
    }

    // f'(x) shows the derivative as a formula, such as 3x^2 - a.
    void show_derivative(std::size_t i) {
        const Expression& expression = *work_[i].expression;
        if (expression.kind != Kind::Call || expression.parts[0]->kind != Kind::Parameter) return;
        if (split_derivative_name(expression.name).order == 0) return;
        const ExpressionPtr written = written_derivative(expression.name);
        if (!written) return;
        const ExpressionPtr shown = with_parameter(written, expression.parts[0]->name);
        lines_[i].result = formula_of(*shown);
        lines_[i].result_text = input_text(*shown);
        lines_[i].copies = {lines_[i].result_text};
    }

    // The derivative as a textbook writes it, with the names of the sheet: for g(x) = f(2x), g' is
    // 2f'(2x). Null if it is too long.
    ExpressionPtr written_derivative(const std::string& name) {
        const auto found = written_.find(name);
        if (found != written_.end()) return found->second;
        const DerivativeName split = split_derivative_name(name);
        const ExpressionPtr source =
            split.order == 1 ? work_[defined_in_.find(split.function)->second].expression
                             : written_derivative(name.substr(0, name.size() - 1));
        ExpressionPtr result = source ? derivative(source, angle_mode_).value_or(nullptr) : nullptr;
        written_.emplace(name, result);
        return result;
    }

    // x and y are the axes, and x2 is more likely a power without its ^ than a name.
    static bool cannot_be_defined(const std::string& name) {
        return name == "x" || name == "y" || looks_like_power(name);
    }
    static bool looks_like_power(const std::string& name) {
        return name.size() == 2 && name.back() >= '2' && name.back() <= '9';
    }

    static std::string not_defined(const std::vector<std::string>& names) {
        if (names.size() > 1) return listed(names) + " are not defined";
        const std::string& name = names.front();
        if (name == "x") return "x is only for curves, and for functions such as f(x) = x^2";
        if (name == "y") return "y can only be at the start of a line, as in y = x^2";
        if (looks_like_power(name)) {
            return std::format("{} is not defined. A power has a ^, as in {}^{}", name, name[0],
                               name[1]);
        }
        return name + " is not defined";
    }

    // Calculates line `other`, which defines `name`, because line `i` needs it. Returns false if it
    // has no value, or if it needs line `i` itself.
    bool need(std::size_t i, std::size_t other, std::string_view name) {
        calculate(other);
        if (lines_[i].kind == LineKind::Wrong) return false;  // they need each other
        if (lines_[other].value || curves_[other].expression) return true;
        set_problem(i, {std::format("{} has no value yet", name), true});
        return false;
    }

    // Ans is the result of the nearest line above that calculates a number.
    bool find_ans(std::size_t i) {
        for (std::size_t other = i; other-- > 0;) {
            const LineKind kind = lines_[other].kind;
            if (kind == LineKind::Empty || lines_[other].has_curve()) continue;
            if (!need(i, other, "The line above")) return false;
            values_.ans = *lines_[other].value;
            ans_line_[i] = other;
            return true;
        }
        set_problem(i, {"There is no result above to go on from", true});
        return false;
    }

    // Every line from `i` on that is being calculated right now needs the next one, and the last
    // one needs line `i` again.
    void report_circle(std::size_t i) {
        const auto first = std::ranges::find(active_, i);
        std::vector<std::string> names;
        for (auto line = first; line != active_.end(); ++line) {
            names.push_back(lines_[*line].name.empty() ? "a line with Ans" : lines_[*line].name);
        }
        const std::string message = names.size() == 1
                                        ? names[0] + " cannot be calculated from itself"
                                        : listed(names) + " need each other, so none has a value";
        for (auto line = first; line != active_.end(); ++line) wrong(*line, message);
    }

    // The names in line `i` have their values now.
    void find_result(std::size_t i) {
        Line& line = lines_[i];
        const Expression& expression = *work_[i].expression;
        line.decimal = uses_decimal(i);
        Prepared prepared = prepare(expression, values_);
        if (prepared.steps > kMaxSteps || prepared.depth > kMaxDepth) {
            return wrong(i, "This takes too long to calculate");
        }
        if (line.has_curve()) {
            if (line.kind == LineKind::Function) values_.functions[line.name] = prepared;
            curves_[i] = std::move(prepared);
            show_derivative(i);
            return;
        }
        const auto value = evaluate(prepared, angle_mode_);
        if (!value) return wrong(i, value.error());
        line.value = *value;
        if (line.kind == LineKind::Variable) {
            values_.variables[line.name] = *value;
            line.adjustable = is_plain_number(expression);
        }
        if (line.adjustable) return;
        const Formula typed = formula_of(expression);
        ShownValue shown = shown_value(*value, line.decimal, &typed);
        line.result = std::move(shown.formula);
        line.result_text = std::move(shown.text);
        line.copies = std::move(shown.copies);
    }

    // Whether line `i` has a number with a decimal point, or uses a line that has one. The lines
    // that it uses are calculated already.
    bool uses_decimal(std::size_t i) const {
        const Expression& expression = *work_[i].expression;
        if (has_decimal(expression)) return true;
        const Uses uses = uses_of(expression);
        const auto decimal_in = [this](std::string_view name) {
            const auto found = defined_in_.find(name);
            return found != defined_in_.end() && lines_[found->second].decimal;
        };
        if (std::ranges::any_of(uses.variables, decimal_in)) return true;
        for (const std::string& name : uses.functions) {
            if (decimal_in(split_derivative_name(name).function)) return true;
        }
        return uses.ans && lines_[ans_line_[i]].decimal;
    }

    // ---- Problems ----

    void wrong(std::size_t i, std::string message) { set_problem(i, {std::move(message)}); }

    void set_problem(std::size_t i, const Problem& problem) {
        lines_[i].kind = problem.unfinished ? LineKind::Unfinished : LineKind::Wrong;
        lines_[i].message = problem.message;
    }

    expr::AngleMode angle_mode_;
    std::vector<Line> lines_;
    std::vector<Prepared> curves_;
    std::vector<Work> work_;
    Names names_;
    std::map<std::string, std::size_t, std::less<>> defined_in_;  // the line of each name
    Values values_;
    std::vector<std::size_t> active_;  // lines being calculated right now, each needed by the last
    std::vector<std::size_t> ans_line_;  // for each line with Ans, the line of its value
    std::map<std::string, ExpressionPtr, std::less<>> written_;  // see written_derivative()
};

}  // namespace

Sheet::Sheet(const std::vector<std::string>& texts, expr::AngleMode angle_mode)
    : angle_mode_(angle_mode) {
    Calculation calculation(texts, angle_mode);
    lines_ = calculation.take_lines();
    curves_ = calculation.take_curves();
}

double Sheet::value_at(std::size_t i, double x) const {
    constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();
    if (!lines_[i].has_curve()) return kNoValue;
    return evaluate(curves_[i], angle_mode_, x).value_or(kNoValue);
}

std::vector<Point> Sheet::curve(std::size_t i, double from, double to, std::size_t count,
                                double smallest_jump) const {
    if (!lines_[i].has_curve()) return {};
    return trace(curves_[i], angle_mode_, from, to, count, smallest_jump);
}

const Prepared* Sheet::slope_of(std::size_t i) const {
    if (!lines_[i].has_curve()) return nullptr;
    if (slopes_.size() != lines_.size()) slopes_.resize(lines_.size());
    std::optional<Prepared>& slope = slopes_[i];
    if (!slope) {
        const std::optional<ExpressionPtr> found = derivative(curves_[i].expression, angle_mode_);
        const Prepared prepared = found ? measure(*found) : Prepared{};
        const bool usable = found && prepared.steps <= kMaxSteps && prepared.depth <= kMaxDepth;
        slope = usable ? prepared : Prepared{};
    }
    return slope->expression ? &*slope : nullptr;
}

double Sheet::slope_at(std::size_t i, double x) const {
    constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();
    const Prepared* slope = slope_of(i);
    if (slope == nullptr) return kNoValue;
    return evaluate(*slope, angle_mode_, x).value_or(kNoValue);
}

std::vector<SpecialPoint> Sheet::points(std::span<const std::size_t> lines,
                                        std::span<const std::size_t> others,
                                        const Search& search) const {
    std::vector<SpecialPoint> found;
    for (const std::size_t i : lines) {
        if (!lines_[i].has_curve()) continue;
        for (SpecialPoint point : special_points(curves_[i], slope_of(i), angle_mode_, search)) {
            point.line = i;
            found.push_back(point);
        }
    }
    std::vector<std::pair<std::size_t, std::size_t>> pairs;
    for (const std::size_t i : lines) {
        for (const std::size_t j : others) {
            if (i == j || !lines_[i].has_curve() || !lines_[j].has_curve()) continue;
            const auto pair = std::minmax(i, j);
            if (!std::ranges::contains(pairs, pair)) pairs.push_back(pair);
        }
    }
    for (const auto& [i, j] : pairs) {
        for (SpecialPoint point :
             intersections(curves_[i], slope_of(i), curves_[j], slope_of(j), angle_mode_, search)) {
            point.line = i;
            point.other = j;
            found.push_back(point);
        }
    }
    return found;
}

std::optional<Range> Sheet::good_range(std::size_t i, double from, double to) const {
    if (!lines_[i].has_curve()) return std::nullopt;
    return sheet::good_range(curves_[i], angle_mode_, from, to);
}

}  // namespace calc::sheet

#include "calc/sheet/sheet.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <format>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>

#include "angles.hpp"
#include "calc/expr/display.hpp"
#include "calc/expr/limits.hpp"
#include "calc/graph/x_values.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/equation.hpp"
#include "calc/sheet/exact.hpp"
#include "calc/sheet/heading.hpp"
#include "calc/sheet/integral.hpp"
#include "calc/sheet/lists.hpp"
#include "calc/sheet/reader.hpp"
#include "calc/sheet/special.hpp"
#include "complex_evaluator.hpp"
#include "conditions.hpp"
#include "elimination.hpp"
#include "equation_system.hpp"
#include "fit_curve.hpp"
#include "fit_letters.hpp"
#include "fit_line.hpp"
#include "linear_form.hpp"
#include "list_names.hpp"
#include "matrices.hpp"
#include "names.hpp"
#include "pairs.hpp"
#include "probability.hpp"
#include "random_line.hpp"
#include "simplify.hpp"
#include "solved_for.hpp"
#include "symbols.hpp"
#include "system_text.hpp"
#include "table_maker.hpp"
#include "table_names.hpp"

namespace calc::sheet {
namespace {

std::vector<std::string> shown_names(std::vector<std::string> names) {
    std::ranges::transform(names, names.begin(), shown_name);
    return names;
}

// Lines can need each other one after the other, which is recursive, so a sheet has a limit.
constexpr std::size_t kMaxLines = 1000;

// Whether the probabilities of X are only decimals. P(X = 1) is 3/8 for B(3, 1/2).
bool has_only_decimals(stats::DistributionKind kind) {
    return !stats::is_discrete(kind) && kind != stats::DistributionKind::Uniform;
}

// Whether a number in the expression is written with a decimal point or an exponent, as 2.5 and
// 2e5 are: then its results are decimals (docs/07-mac-app.md, section 3, step 20).
bool has_decimal(const Expression& expression) {
    if (expression.kind == Kind::Number &&
        expression.name.find_first_of(".eE") != std::string::npos) {
        return true;
    }
    if (expression.kind == Kind::Special && expression.special->distribution &&
        has_only_decimals(*expression.special->distribution)) {
        return true;  // normalcdf(0, 1)
    }
    return std::ranges::any_of(expression.parts,
                               [](const ExpressionPtr& part) { return has_decimal(*part); });
}

// 3 or -3, as it was typed.
bool is_plain_number(const Expression& expression) {
    if (expression.kind == Kind::Negate) return expression.parts[0]->kind == Kind::Number;
    return expression.kind == Kind::Number;
}

// 2, -2, 1/2 or -3/4: only numbers.
bool is_ratio(const Expression& e) {
    if (e.kind == Kind::Negate) return is_ratio(*e.parts[0]);
    if (e.kind == Kind::Divide) return is_ratio(*e.parts[0]) && is_ratio(*e.parts[1]);
    return e.kind == Kind::Number;
}

// Whether a bracket is still open at the end, as in u · [4, 5, 6 and |u.
bool has_open_bracket(std::span<const Token> tokens) {
    int depth = 0;
    bool in_bars = false;
    for (const Token& token : tokens) {
        if (opens(token.kind)) ++depth;
        if (closes(token.kind)) --depth;
        if (token.kind == TokenKind::Bar) in_bars = !in_bars;
    }
    return depth != 0 || in_bars;
}

// <, ≤, > and ≥, which give the range of an equation, as in x^2 = 2, x > 0.
bool is_less(TokenKind kind) { return kind == TokenKind::Less || kind == TokenKind::LessEqual; }

std::string_view comparison_sign(TokenKind kind) {
    switch (kind) {
        case TokenKind::Less:
            return "<";
        case TokenKind::LessEqual:
            return "≤";
        case TokenKind::Greater:
            return ">";
        default:
            return "≥";
    }
}

// The expression, with `curve` as the y that it uses: "y@3", if line 3 says what y is. In the
// formula of a column, and in sum((y - y(x))^2), y(x) is that curve too, which in a line could also
// be y times x.
ExpressionPtr with_curve_of_y(const ExpressionPtr& e, const std::string& curve,
                              bool in_column = false) {
    const bool in_list = in_column || (e->kind == Kind::Special && takes_list(e->special->id));
    const ExpressionPtr changed =
        with_parts(e, e->parts.size(), [&curve, in_list](const ExpressionPtr& part) {
            return with_curve_of_y(part, curve, in_list);
        });
    const bool y = in_column && e->name == "y";
    if (e->kind != Kind::Call || !(y || is_curve_of_y(e->name))) return changed;
    Expression call = *changed;
    call.name = y ? curve : curve + e->name.substr(kCurveOfY.size());
    return std::make_shared<const Expression>(std::move(call));
}

// The derivative of a prepared expression, to calculate with. Nothing if that takes too long.
std::optional<Prepared> prepared_derivative(const ExpressionPtr& expression,
                                            expr::AngleMode angle_mode) {
    const std::optional<ExpressionPtr> found = derivative_in_domain(expression, angle_mode);
    if (!found) return std::nullopt;
    const Prepared prepared = measure(*found);
    if (prepared.steps > kMaxSteps || prepared.depth > kMaxDepth) return std::nullopt;
    return prepared;
}

// The expression, with what each derivative such as (x^2)' is in its place. `derive` finds it for
// one '. Null if `derive` gives null.
template <class Derive>
ExpressionPtr with_derivatives(const ExpressionPtr& e, Derive derive) {
    bool found_all = true;
    const std::size_t count = e->kind == Kind::Call ? 1 : e->parts.size();  // not in its function
    ExpressionPtr result = with_parts(e, count, [&](const ExpressionPtr& part) {
        ExpressionPtr inner = with_derivatives(part, derive);
        found_all = found_all && inner;
        return inner ? inner : part;
    });
    if (!found_all) return nullptr;
    if (e->kind != Kind::Derivative) return result;
    result = result->parts[0];
    for (std::size_t k = 0; result && k < e->name.size(); ++k) result = derive(result);
    return result;
}

// All the names, functions and other things that the expressions use.
Uses uses_of_all(std::span<const Expression* const> expressions) {
    Uses all;
    for (const Expression* expression : expressions) {
        const Uses uses = uses_of(*expression);
        for (const std::string& name : uses.variables) {
            if (!std::ranges::contains(all.variables, name)) all.variables.push_back(name);
        }
        for (const std::string& name : uses.functions) {
            if (!std::ranges::contains(all.functions, name)) all.functions.push_back(name);
        }
        for (const std::string& name : uses.randoms) {
            if (!std::ranges::contains(all.randoms, name)) all.randoms.push_back(name);
        }
        for (const ColumnCode code : uses.columns) {
            if (!std::ranges::contains(all.columns, code)) all.columns.push_back(code);
        }
        all.parameter = all.parameter || uses.parameter;
        all.ans = all.ans || uses.ans;
        all.integral = all.integral || uses.integral;
    }
    return all;
}

// The number e that is not the base of a power: a person who writes a + e x may want a number to be
// found for it.
bool has_lonely_e(const Expression& e) {
    for (std::size_t k = 0; k < e.parts.size(); ++k) {
        const Expression& part = *e.parts[k];
        const bool is_e = part.kind == Kind::Constant && part.builtin->id == expr::Builtin::E;
        if (is_e ? !(e.kind == Kind::Power && k == 0) : has_lonely_e(part)) return true;
    }
    return false;
}

// R² or r with 4 digits, or with as many as it takes to see that it is not 1 or -1: `missing` is
// how far it is from that.
std::string part_of_one(double value, double missing) {
    constexpr int kMostDigits = 10;
    if (missing == 0) return value < 0 ? "−1" : "1";
    const int digits = std::max(4, static_cast<int>(std::ceil(-std::log10(missing))));
    if (digits > kMostDigits) return value < 0 ? "< −0.9999999999" : "> 0.9999999999";
    const std::string rounded = std::format("{:.{}f}", value, digits);
    std::string text = expr::format_for_display(std::strtod(rounded.c_str(), nullptr));
    if (text.starts_with('-')) text.replace(0, 1, "−");
    return text;
}

// The expression, with a number in the place of its parameter: P(X ≤ 3) for P(X ≤ k).
ExpressionPtr with_value(const ExpressionPtr& e, double value) {
    if (e->kind == Kind::Parameter) {
        return std::make_shared<const Expression>(
            Expression{.value = value, .name = expr::format_for_display(value)});
    }
    const std::size_t count = e->kind == Kind::Call ? 1 : e->parts.size();
    return with_parts(e, count, [value](const ExpressionPtr& p) { return with_value(p, value); });
}

// What has this distribution. Its numbers have no names.
RandomVariable random_variable(const stats::Distribution& distribution) {
    RandomVariable x{.kind = distribution.kind};
    for (std::size_t k = 0; k < stats::count_of_numbers(x.kind); ++k) {
        x.numbers.push_back(measure(std::make_shared<const Expression>(
            Expression{.value = k == 0 ? distribution.first : distribution.second})));
    }
    return x;
}

// Reads and calculates the lines of a sheet, in three rounds: what each line defines; what it
// calculates, which can only be read when all the names are known; and the results, in the order in
// which the lines need each other. The columns of tables are like lines behind the others.
class Calculation {
  public:
    Calculation(const std::vector<std::string>& texts, const std::vector<PlacedTable>& tables,
                expr::AngleMode angle_mode, const std::vector<std::size_t>& fitted_itself,
                const std::vector<std::size_t>& all_solutions)
        : angle_mode_(angle_mode),
          fitted_itself_(fitted_itself),
          all_solutions_(all_solutions),
          curves_(texts.size()),
          integrands_(texts.size()),
          work_(texts.size()),
          ans_line_(texts.size(), 0) {
        values_.randoms.emplace(kStandardNormal, random_variable({}));
        for (const std::string& text : texts) lines_.push_back({.text = text});
        for (std::size_t i = kMaxLines; i < lines_.size(); ++i)
            wrong(i, "There are too many lines");
        const std::size_t count = std::min(lines_.size(), kMaxLines);
        read_left_sides(count, tables);
        find_fits(count, tables);
        find_condition_letters(count);
        find_curves_of_y(count);
        read_names_of_tables(tables, true);
        find_nameless_columns();
        read_headings(tables);
        for (std::size_t i = 0; i < count; ++i) read_right_side(i);
        for (std::size_t i = 0; i < count; ++i) {
            if (!work_[i].letters.empty()) read_conditions(i);  // with the numbers of X
        }
        for (std::size_t i = texts.size(); i < lines_.size(); ++i) read_column(i);
        for (std::size_t i = 0; i < count; ++i) calculate(i);
        for (std::size_t i = texts.size(); i < lines_.size(); ++i) calculate(i);
        for (std::size_t i = 0; i < work_.size() && !uses_angles_; ++i) {
            const Work& work = work_[i];
            uses_angles_ = has_angles(work.tokens, i) || has_angles(work.right_tokens, i) ||
                           has_angles(work.range_tokens, i) ||
                           std::ranges::any_of(work.system, [&](const WrittenEquation& equation) {
                               return has_angles(equation.left_tokens, i) ||
                                      has_angles(equation.right_tokens, i);
                           });
        }
        for (std::size_t i = 0; i < count; ++i) {
            const std::string& parameter = work_[i].parameter;
            lines_[i].parameter = is_nameless_column(parameter) ? "" : parameter;
            lines_[i].letters = work_[i].fit ? work_[i].fit->letters : work_[i].letters;
            lines_[i].needs = names_needed(i);
            if (std::ranges::contains(lines_[i].needs, kAns)) lines_[i].ans_line = line_of_ans(i);
            if (curves_[i].expression) lines_[i].shape = shape_of(*curves_[i].expression);
        }
        finish_tables();
        lines_.resize(texts.size());
        curves_.resize(texts.size());
        integrands_.resize(texts.size());
    }

    std::map<std::size_t, Names> take_own_names() {
        std::map<std::size_t, Names> all;
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            if (work_[i].fit) all.emplace(i, std::move(work_[i].fit->names));
            if (work_[i].y_is_name) all.emplace(i, names_with_y_);
            if (work_[i].names) all.emplace(i, std::move(*work_[i].names));
        }
        return all;
    }
    Names take_names() { return std::move(names_); }
    std::vector<Line> take_lines() { return std::move(lines_); }
    std::vector<Table> take_tables() {
        std::vector<Table> all;
        for (TableWork& work : tables_) all.push_back(work.maker.take());
        return all;
    }
    std::vector<Prepared> take_curves() { return std::move(curves_); }
    std::vector<Prepared> take_integrands() { return std::move(integrands_); }
    std::vector<std::size_t> take_y_lines() { return std::move(y_lines_); }
    bool uses_angles() const { return uses_angles_; }

  private:
    enum class State { New, Active, Done };
    // An end of the range of an equation: 0 in 0 ≤ x ≤ 2pi.
    struct End {
        ExpressionPtr expression{};
        bool included = true;  // ≤ and ≥, not < and >
    };
    // Whether a value is an angle in radians: one with asin, acos or atan is; and one with π is, if
    // it is beside such a one, as in pi - asin(0.6).
    enum class Angle { None, Pi, Inverse };
    // One of the equations of P(X < 5) = 0.1, P(X > 9) = 0.3, or of 2x + y = 5, x - y = 1.
    struct WrittenEquation {
        std::vector<Token> left_tokens{};  // with an End
        std::vector<Token> right_tokens{};
        // For P( ), the letter that it is solved for, which is the parameter of its sides. Empty
        // for the two conditions that only say together what two letters are.
        std::string letter{};
        ExpressionPtr left{};
        ExpressionPtr right{};
        // The numbers of X, if the letter is in them, as in X ~ N(100, s).
        std::map<std::string, std::vector<ExpressionPtr>> randoms{};
    };
    struct Work {
        // What the line calculates: all of it, or what is after the =; for an equation, what is
        // before the =. Empty if there is nothing to calculate, because the line is empty or wrong.
        std::vector<Token> tokens{};
        std::string parameter = "x";  // for an equation, its unknown
        bool starts_with_y = false;   // y = x^2
        // 2x + y = 5, whose curve is that of y = 5 - 2x (step 23): `tokens` and `right_tokens` are
        // its sides, and `expression` is 5 - 2x.
        bool solved_for_y = false;
        std::vector<std::string> names_in_order{};  // the names in its sides, as they are typed
        bool y_is_name = false;                     // the y(x + 1) of y(x + 1) = 3 is y times x + 1
        ExpressionPtr expression{};
        State state = State::New;

        // An equation, such as sin(x) = 1/2, 0 ≤ x ≤ 2pi (step 20): what is after the =, and the
        // range after the comma, if there is one.
        bool equation = false;
        std::vector<Token> right_tokens{};
        std::vector<Token> range_tokens{};
        ExpressionPtr right{};
        std::optional<End> from{};
        std::optional<End> to{};
        std::optional<Formula> range_formula{};

        // Points, such as (1, 2), (3, 4) (step 22): their coordinates.
        bool are_points = false;
        bool like_a_call = false;  // P(2, 3), not P = (2, 3)
        std::vector<Pair> pairs{};
        std::vector<std::array<ExpressionPtr, 2>> coordinates{};

        // Angles (step 21). The ends of the range, or of the integral that the line is, as they are
        // written.
        std::vector<WrittenAngle> ends{};
        bool radians = false;  // the line, or one that it uses, has an angle in radians, as pi/6
        Angle angle = Angle::None;  // what its value is

        // A line that fits a formula to a table (step 22), such as v = u + a t.
        std::optional<FitLine> fit{};

        // X ~ N(100, 15) (step 23): the expressions of its numbers. For N(100, 15^2), which gives
        // the variance, the second one is 15.
        bool tilde = false;  // there is a ~ in the line
        std::optional<RandomLine> random{};
        std::vector<ExpressionPtr> numbers{};

        // An equation with a P( ), such as P(X < a) = 0.95: the letters without a value that it
        // finds, in the order in which it does.
        std::vector<WrittenEquation> conditions{};
        std::vector<std::string> letters{};
        // Instead of letters: those without a value, if there are more or fewer than conditions
        std::optional<std::vector<std::string>> unsolved{};
        std::map<std::string, std::vector<double>, std::less<>> found{};  // what each letter can be

        // A system of equations, such as 2x + y = 5, x - y = 1 (step 23): `system` is empty if
        // there is something wrong with it.
        bool is_system = false;
        std::vector<WrittenEquation> system{};
        std::vector<std::string> unknowns{};  // x, y and the other names without a value
        std::optional<Names> names{};         // those of the sheet, and the unknowns

        GridPtr matrix{};  // the value, if it is one: A^-1 (step 23)

        // Of an equation that is solved, for a line that goes on from it (step 24): its solution,
        // if it has only one, or why Ans has no value there.
        std::optional<Complex> solution{};
        bool solution_is_rounded = false;
        std::string why_no_solution{};

        // A column of a table (step 22): the index of the table, and of the column in it.
        std::optional<std::size_t> table{};
        std::size_t column = 0;
        bool calculated = false;  // from a formula at its top, which can use the other columns
    };
    struct TableWork {
        TableMaker maker;
        Names names{};               // for the formulas of its columns
        std::size_t first_line = 0;  // the line of its first column; the others follow
    };

    // ---- First round: what is before the = ----

    // Reads what each line defines, but not those that have a `fit`; and what the columns are,
    // unless the fits have read them for the last time.
    void read_left_sides(std::size_t count, const std::vector<PlacedTable>& tables,
                         bool keep_columns = false) {
        names_ = {.angle_mode = angle_mode_};
        defined_in_.clear();
        for (std::size_t i = 0; i < count; ++i) {
            std::string text = std::move(lines_[i].text);
            lines_[i] = {.text = std::move(text)};
            if (work_[i].fit) continue;
            work_[i] = {};
            read_left_side(i);
        }
        for (std::size_t i = 0; i < count; ++i) read_named_point(i);
        for (std::size_t i = 0; i < count; ++i) read_random(i);
        if (!keep_columns) read_names_of_tables(tables, false);
        for (const TableNames& table : table_names_) {
            for (const TableNames::Column& column : table.columns) {
                if (!is_nameless_column(column.name)) names_.columns.insert(column.name);
            }
        }
    }

    void read_left_side(std::size_t i) {
        Line& line = lines_[i];
        Work& work = work_[i];
        if (line.text.size() > expr::kMaxInputLength) return wrong(i, "This line is too long");
        Tokens read = tokenize(line.text);
        std::vector<Token>& tokens = read.tokens;
        if (tokens[first_sign(tokens, TokenKind::Tilde)].kind == TokenKind::Tilde) {
            work.tilde = true;  // for read_random()
            work.tokens = std::move(tokens);
            if (read.problem) line.problem = *read.problem;
            return;
        }
        const auto equals =
            tokens.begin() + static_cast<std::ptrdiff_t>(first_sign(tokens, TokenKind::Equals));
        if (equals->kind == TokenKind::End) {
            if (read.problem) return set_problem(i, *read.problem);
            if (tokens.size() == 1) return;  // an empty line
            line.kind = LineKind::Number;    // or a curve, if there is an x in it
            work.tokens = std::move(tokens);
            return find_points(i);
        }
        if (const auto problem = equations_in_other_signs(tokens, line.text)) {
            return set_problem(i, *problem);
        }
        if (find_system(i, read)) return;

        const std::span<const Token> left(tokens.begin(), equals);
        const bool nothing_after = tokens.end() - equals == 2 && !read.problem;
        if (!define(i, left)) {
            if (line.kind == LineKind::Wrong) return;
            if (left.empty()) return wrong(i, "Something is missing before =");
            // f(x, y) = …, but not an equation such as ∫(a x, 0, 1) = 2 or max(x, 1) = 2.
            if (left.size() > 2 && left[0].kind == TokenKind::Word && left[0].text != "int" &&
                left[1].kind == TokenKind::Open && !find_known_name(left[0].text) &&
                find_special(left[0].text) == nullptr &&
                std::ranges::contains(left, TokenKind::Comma, &Token::kind)) {
                return wrong(i, "A function can only have one value yet, as in f(x) = x^2",
                             left[1].from, left.back().to);
            }
            // Many people end a calculation with =, as in 2+3=.
            if (nothing_after) {
                line.kind = LineKind::Number;
                tokens.erase(equals);
                work.tokens = std::move(tokens);
                return;
            }
            line.kind = LineKind::Equation;
            work.equation = true;
            if (read.problem) return set_problem(i, *read.problem);
            const auto at = static_cast<std::size_t>(equals - tokens.begin());
            return split_equation(i, std::move(tokens), at);
        }
        // From here on the name is defined, even if it has no value.
        if (read.problem) return set_problem(i, *read.problem);
        if (nothing_after) return unfinished(i, "Something is missing after =");
        work.tokens.assign(equals + 1, tokens.end());
        if (line.kind == LineKind::Variable) find_points(i);
    }

    // Finds out whether line `i` is a point, such as (2, 3) or P = (2, 3), or more of them.
    void find_points(std::size_t i) {
        Work& work = work_[i];
        auto pairs = read_pairs(work.tokens);
        if (!pairs) return;
        work.are_points = true;
        if (!lines_[i].name.empty() && pairs->pairs.size() + (pairs->problem ? 1 : 0) > 1) {
            pairs->pairs.resize(1);
            pairs->problem = {.message = std::string(kNamedPoint)};
        }
        lines_[i].kind = LineKind::Points;
        if (pairs->list) {
            const auto [from, to] = *pairs->list;
            pairs->problem->instead = "[" + lines_[i].text.substr(from, to - from) + "]";
        }
        work.pairs = std::move(pairs->pairs);
        if (pairs->problem) set_problem(i, *pairs->problem);
    }

    // P(2, 3) is P = (2, 3), as textbooks write it, unless a line defines a function P.
    void read_named_point(std::size_t i) {
        Work& work = work_[i];
        if (lines_[i].kind != LineKind::Number || work.tokens.size() < 2) return;
        const Token name = work.tokens.front();
        const bool capital =
            name.kind == TokenKind::Word && name.text[0] >= 'A' && name.text[0] <= 'Z';
        if (!capital || find_known_name(name.text) || find_special(name.text) != nullptr ||
            names_.functions.contains(name.text) ||
            !read_pairs(std::span(work.tokens).subspan(1))) {
            return;
        }
        if (defined_in_.contains(name.text)) {
            work.tokens.clear();
            return wrong(i, std::format("{} is already defined in another line", name.text),
                         name.from, name.to);
        }
        defined_in_.emplace(name.text, i);
        names_.variables.insert(name.text);
        lines_[i].name = name.text;
        work.like_a_call = true;
        work.tokens.erase(work.tokens.begin());
        find_points(i);
    }

    // Reads line `i` if it has a ~: X ~ N(100, 15), or else a fit without a table.
    void read_random(std::size_t i) {
        Work& work = work_[i];
        if (!work.tilde || work.fit) return;
        const std::vector<Token> tokens = std::move(work.tokens);
        work.tokens.clear();
        Problem problem = std::move(lines_[i].problem);
        lines_[i].problem = {};
        std::optional<RandomLine> random = read_random_line(tokens, names_);
        if (!random) return wrong_fit(i, tokens);
        lines_[i].kind = LineKind::Distribution;
        const std::string& name = random->name;
        const Token& typed = random->typed_name;
        if (find_known_name(name)) {
            return wrong(i, std::format("{} already has a meaning, so it cannot be defined", name),
                         typed.from, typed.to);
        }
        if (defined_in_.contains(name)) {
            return wrong(i, std::format("{} is already defined in another line", name), typed.from,
                         typed.to);
        }
        defined_in_.emplace(name, i);
        names_.randoms.insert(name);
        lines_[i].name = name;
        if (!problem.message.empty()) return set_problem(i, std::move(problem));
        work.random = std::move(random);
    }

    // Reads what is before the =: a, f(x) or y. Returns false if it is none of them, as for the
    // equations x = 2, sin(x) = 1/2 and f'(x) = 0, and a second f(x) = … for the same f; or if the
    // line is wrong.
    bool define(std::size_t i, std::span<const Token> left) {
        const bool function = left.size() == 4 && left[1].kind == TokenKind::Open &&
                              left[2].kind == TokenKind::Word && left[3].kind == TokenKind::Close;
        if (left.empty() || left[0].kind != TokenKind::Word || !(function || left.size() == 1)) {
            return false;
        }
        Line& line = lines_[i];
        const std::string& name = left[0].text;
        const auto wrong_word = [&](const Token& word, std::string message) {
            wrong(i, std::move(message), word.from, word.to);
            return false;
        };
        if (name == "x" && function) {
            return wrong_word(left[0],
                              "x is the horizontal axis. Use another name for the function");
        }
        if (name == "x") return false;                                  // a vertical line
        if (!function && (name == "xy" || name == "yx")) return false;  // xy = 6 is x·y = 6
        // Neither sin(x) = 1/2 nor mean(v) = 5 says what something is. But mean = 5, re = 6.37e6
        // and Q1(t) = 5t do, and re(t) = 5t, but not re(z) = 3: that is about the real part of z.
        const SpecialFunction* const special = find_special(name);
        const bool is_special = special != nullptr && special->name == name;
        if (find_known_name(name) || is_special) {
            if (function && !(is_special && can_be_any_name(special->id))) return false;
            if (function && takes_complex(special->id) && left[2].text == "z") return false;
            if (!is_special || !can_be_variable(special->id)) {
                return wrong_word(
                    left[0],
                    std::format("{} already has a meaning, so it cannot be defined", name));
            }
        }
        if (name != "y") {
            const auto found = defined_in_.find(name);
            if (found != defined_in_.end()) {
                if (function && lines_[found->second].kind == LineKind::Function) return false;
                return wrong_word(left[0],
                                  std::format("{} is already defined in another line", name));
            }
        }
        if (function) {
            if (find_known_name(left[2].text)) {
                return wrong_word(
                    left[2],
                    std::format("{} already has a meaning. Use another letter, as in {}(x)",
                                left[2].text, name));
            }
            work_[i].parameter = left[2].text;
        }
        if (name == "y") {
            line.kind = LineKind::Curve;
            work_[i].starts_with_y = true;
            return true;
        }
        defined_in_.emplace(name, i);
        line.name = name;
        line.kind = function ? LineKind::Function : LineKind::Variable;
        (function ? names_.functions : names_.variables).insert(name);
        return true;
    }

    // ---- Fits (step 22) ----

    // Reads the headings of the tables beside the names that the lines define. They are read
    // `again` when the names that the fits define are known too, for m t + b at the top of a
    // column. But then the columns with numbers stay what they are for the fits.
    void read_names_of_tables(const std::vector<PlacedTable>& tables, bool again) {
        std::vector<std::vector<ProperHeading>> before = std::exchange(headings_, {});
        table_names_.clear();
        for (const PlacedTable& placed : tables) {
            const TypedTable& typed = *placed.typed;
            std::vector<NewHeading> headings;
            for (std::size_t c = 0; c < typed.columns().size(); ++c) {
                headings.push_back({.text = typed.columns()[c].heading,
                                    .typed = is_typed(typed, c),
                                    .is_new = false});
                if (again && is_typed(typed, c)) {
                    headings.back().read = std::move(before[headings_.size()][c]);
                }
            }
            headings_.push_back(proper_headings(headings, names_));
            TableNames& table = table_names_.emplace_back(TableNames{.line = placed.line});
            for (const ProperHeading& proper : headings_.back()) {
                const std::size_t c = table.columns.size();
                table.columns.push_back({.name = name_inside(proper.heading, c),
                                         .formula = proper.heading.formula,
                                         .typed = is_typed(typed, c)});
            }
        }
    }
    static bool is_typed(const TypedTable& typed, std::size_t column) {
        return (column == 0 && typed.steps()) || typed.has_cells(column);
    }
    // What the column is called in formulas.
    static std::string name_inside(const Heading& heading, std::size_t column) {
        return heading.name.empty() ? nameless_column(column) : heading.name;
    }

    // Finds the lines that fit a formula to a table (fit_line.hpp). Which ones do depends on the
    // names that the other lines define, and that depends on which lines do. So this starts with
    // all that could be fits, and looks again until nothing changes.
    void find_fits(std::size_t count, const std::vector<PlacedTable>& tables) {
        constexpr int kMostRounds = 5;
        if (tables.empty()) return;
        std::vector<std::size_t> possible;
        for (std::size_t i = 0; i < count; ++i) {
            if (lines_[i].text.size() > expr::kMaxInputLength || work_[i].random ||
                work_[i].is_system) {
                continue;
            }
            if (!can_be_fit(tokenize(lines_[i].text).tokens, table_names_)) continue;
            possible.push_back(i);
            work_[i].fit = FitLine{};
        }
        if (possible.empty()) return;
        std::vector<std::string> functions;
        bool changes = true;
        for (int round = 0; changes && round < kMostRounds; ++round) {
            read_left_sides(count, tables);
            changes = false;
            std::vector<std::optional<FitLine>> found;
            std::vector<std::string> found_functions;
            for (const std::size_t i : possible) {
                found.push_back(read_fit_line(lines_[i].text, i, names_, functions, table_names_));
                changes = changes || found.back().has_value() != work_[i].fit.has_value();
                if (found.back()) found_functions.push_back(function_of(*found.back()));
            }
            changes = changes || found_functions != functions;
            functions = std::move(found_functions);
            for (std::size_t k = 0; k < possible.size(); ++k) {
                work_[possible[k]].fit = std::move(found[k]);
            }
        }
        if (changes) read_left_sides(count, tables, true);
        for (const std::size_t i : possible) {
            if (work_[i].fit) define_fit(i);
        }
        // Two curves for the same column have no name, because nobody could tell which one is
        // meant.
        for (const std::size_t i : possible) {
            if (defined_twice_.contains(lines_[i].name)) lines_[i].name.clear();
        }
    }

    // What other lines can call the curve of a fit: v, as in v(6). "" for a column without a name.
    std::string function_of(const FitLine& fit) const {
        if (!fit.target) return "";
        const std::string& name = table_names_[fit.table].columns[*fit.target].name;
        return is_nameless_column(name) ? "" : name;
    }

    // Lets other lines use what line `i` finds: its letters, and its curve.
    void define_fit(std::size_t i) {
        Work& work = work_[i];
        work = {.parameter = work.fit->parameter, .fit = std::move(work.fit)};
        const FitLine& fit = *work.fit;
        lines_[i].kind = LineKind::Fit;
        work.tokens = fit.right_tokens;
        work.right_tokens = fit.left_tokens;
        const auto define = [&](const std::string& name) {
            const auto [place, is_new] = defined_in_.emplace(name, i);
            if (!is_new && work_[place->second].fit) defined_twice_.insert(name);
            return is_new;
        };
        for (const std::string& letter : fit.letters) {
            if (!define(letter)) defined_twice_.insert(letter);
            names_.variables.insert(letter);
        }
        const std::string function = function_of(fit);
        if (function == "y") {
            work.starts_with_y = true;
        } else if (!function.empty() && define(function)) {
            names_.functions.insert(function);
            lines_[i].name = function;
        }
    }

    // What to say to a line with ~ that has no table, and no distribution such as N(100, 15).
    void wrong_fit(std::size_t i, std::span<const Token> tokens) {
        const std::size_t tilde = first_sign(tokens, TokenKind::Tilde);
        const std::span<const Token> left = tokens.first(tilde);
        const std::span<const Token> right = tokens.subspan(tilde + 1);
        if (left.empty()) return wrong(i, "Something is missing before ~");
        const bool word = left.size() == 1 && left[0].kind == TokenKind::Word;
        const std::string x = word ? random_name(left[0].text) : "X";
        if (right.size() == 1) {
            return unfinished(i,
                              std::format("After ~ goes a distribution, as in {} ~ N(100, 15)", x));
        }
        const DistributionName* const known =
            right[0].kind == TokenKind::Word ? sheet::find_distribution(right[0].text) : nullptr;
        if (known != nullptr && word && right.size() == 2) {  // X ~ N
            return unfinished(i, needs_numbers(*known));
        }
        if (known != nullptr && right.size() > 2 && right[1].kind == TokenKind::Open) {
            if (std::ranges::contains(left, TokenKind::Comma, &Token::kind)) {  // X, Y ~ N(0, 1)
                return wrong(i, "Each random variable needs a line of its own", left.front().from,
                             left.back().to);
            }
            if (!word) {  // 2X ~ N(0, 1)
                return wrong(i, "Before ~ goes a name, as in X ~ N(100, 15)", left.front().from,
                             left.back().to);
            }
            const std::size_t end = 2 + end_of_group(right.subspan(2));
            if (right[end].kind != TokenKind::End) {  // X ~ N(0, 1) + 3
                return wrong(i,
                             "A line with a distribution ends after it. The rest needs another "
                             "line",
                             right[end].from, right[right.size() - 2].to);
            }
        }
        const bool random = word && left[0].text != "x" && left[0].text == x;  // X, not y
        if (table_names_.empty()) {
            return wrong(i, random ? std::format("After ~ goes a distribution, as in {} ~ "
                                                 "N(100, 15)",
                                                 x)
                                   : "~ fits a formula to a table, and there is no table yet");
        }
        std::string message = "Before ~ goes a column of a table, as in y ~ m x + b";
        if (left.size() == 1 && left[0].kind == TokenKind::Word) {
            message = shown_name(left[0].text) + " is not a column of a table";
        }
        wrong(i, std::move(message), left.front().from, left.back().to);
    }

    // The place behind the ) that closes a group whose ( is before these tokens.
    static std::size_t end_of_group(std::span<const Token> tokens) {
        int depth = 1;
        std::size_t k = 0;
        for (; tokens[k].kind != TokenKind::End && depth > 0; ++k) {
            if (opens(tokens[k].kind)) ++depth;
            if (closes(tokens[k].kind)) --depth;
        }
        return k;
    }

    // "N needs two numbers, as in N(100, 15)"
    static std::string needs_numbers(const DistributionName& distribution) {
        const bool two = stats::count_of_numbers(distribution.kind) == 2;
        const std::string_view shown = distribution.shown.substr(0, distribution.shown.find('('));
        const std::string_view numbers = distribution.example.substr(distribution.name.size());
        return std::format("{0} needs {1}, as in {0}{2}", shown, two ? "two numbers" : "one number",
                           numbers);
    }

    // ---- Conditions such as P(X < a) = 0.95 (step 23) ----

    // Finds the equations with a P( ) that say what a letter without a value is, so that other
    // lines can use it. In P(X < b) = 0.9 and P(X < a + b) = 0.95 the first one says what b is, and
    // only then the second one what a is: so this looks again until no more letters are found.
    void find_condition_letters(std::size_t count) {
        std::vector<std::size_t> open;
        for (std::size_t i = 0; i < count; ++i) {
            if (!work_[i].equation || !lines_[i].problem.message.empty()) continue;
            split_conditions(i);
            if (!work_[i].conditions.empty()) open.push_back(i);
        }
        while (!open.empty()) {
            std::vector<std::size_t> found;
            for (const std::size_t i : open) {
                if (order_conditions(i)) found.push_back(i);
            }
            if (found.empty()) break;
            for (const std::size_t i : found) {
                std::erase(open, i);
                for (const std::string& letter : work_[i].letters) {
                    if (letter == "x") continue;  // that of this equation only
                    if (!defined_in_.emplace(letter, i).second) defined_twice_.insert(letter);
                }
            }
            for (const std::size_t i : found) {
                for (const std::string& letter : work_[i].letters) {
                    if (letter != "x") names_.variables.insert(letter);
                }
            }
        }
        for (const std::size_t i : open) {
            if (!work_[i].unsolved) work_[i].conditions.clear();  // an ordinary equation
        }
    }

    // Finds out whether equation `i` has a P( ) with a random variable in it, and which conditions
    // it is made of. What is left of its range tokens is a range.
    void split_conditions(std::size_t i) {
        Work& work = work_[i];
        const auto has_probability = [this](const std::vector<Token>& tokens) {
            for (std::size_t k = 0; k + 1 < tokens.size(); ++k) {
                const auto place = probability_at(tokens, k);
                if (place && random_in(tokens, *place, names_)) return true;
            }
            return false;
        };
        if (!has_probability(work.tokens) && !has_probability(work.right_tokens)) return;
        work.conditions = {{.left_tokens = work.tokens, .right_tokens = work.right_tokens}};
        while (work.range_tokens.size() > 1) {
            const std::vector<Token>& tokens = work.range_tokens;
            const std::size_t equals = first_sign(tokens, TokenKind::Equals);
            if (tokens[equals].kind == TokenKind::End) {
                if (!has_probability(tokens)) return;  // a > 0
                work.conditions.clear();
                work.tokens.clear();
                return unfinished(i, "The second condition needs its =, as in P(X > 9) = 0.3");
            }
            const std::size_t comma = comma_in(tokens, equals + 1);
            const auto at = [&tokens](std::size_t k) {
                return tokens.begin() + static_cast<std::ptrdiff_t>(k);
            };
            WrittenEquation next{.left_tokens = {tokens.begin(), at(equals)},
                                 .right_tokens = {at(equals + 1), at(comma)}};
            next.left_tokens.push_back({TokenKind::End});
            next.right_tokens.push_back({TokenKind::End});
            work.conditions.push_back(std::move(next));
            if (tokens[comma].kind == TokenKind::End) {
                work.range_tokens.clear();
            } else {
                work.range_tokens = {at(comma + 1), tokens.end()};
            }
        }
    }

    // The letters without a value in an expression of line `i`, and in the numbers of its random
    // variables: a and s in P(X < a), if X ~ N(100, s). Nothing if it cannot be read.
    std::optional<std::vector<std::string>> open_letters(std::span<const Token> tokens,
                                                         std::size_t i) const {
        const auto expression = read(tokens, i);
        if (!expression) return std::nullopt;
        const Uses uses = uses_of(**expression);
        std::vector<std::string> letters;
        const auto add = [&](const std::vector<std::string>& names) {
            for (const std::string& name : names) {
                if (names_.variables.contains(name) || is_column_somewhere(name) ||
                    std::ranges::contains(letters, name)) {
                    continue;
                }
                letters.push_back(name);
            }
        };
        add(uses.variables);
        if (uses.parameter) letters.push_back("x");
        for (const std::string& name : uses.randoms) {
            const auto line = defined_in_.find(name);
            if (line == defined_in_.end() || !work_[line->second].random) continue;
            for (const std::vector<Token>& number : work_[line->second].random->numbers) {
                const auto inner = read(number, line->second);
                if (inner) add(uses_of(**inner).variables);
            }
        }
        return letters;
    }

    // Finds the order in which the conditions of line `i` say what its letters are: always the one
    // that has only one more letter without a value. Returns false if there is no such order.
    bool order_conditions(std::size_t i) {
        Work& work = work_[i];
        work.letters.clear();
        work.unsolved.reset();
        std::vector<WrittenEquation> ordered;
        std::vector<WrittenEquation> rest = work.conditions;
        while (!rest.empty()) {
            std::vector<std::string> all;
            std::optional<std::size_t> next;
            for (std::size_t k = 0; k < rest.size(); ++k) {
                std::vector<std::string> letters;
                for (const std::vector<Token>* side :
                     {&rest[k].left_tokens, &rest[k].right_tokens}) {
                    const auto found = open_letters(*side, i);
                    if (!found) return false;
                    for (const std::string& letter : *found) {
                        if (std::ranges::contains(work.letters, letter)) continue;
                        if (!std::ranges::contains(letters, letter)) letters.push_back(letter);
                        if (!std::ranges::contains(all, letter)) all.push_back(letter);
                    }
                }
                if (letters.size() != 1 || next) continue;
                next = k;
                rest[k].letter = letters.front();
            }
            if (next) {
                work.letters.push_back(rest[*next].letter);
                ordered.push_back(std::move(rest[*next]));
                rest.erase(rest.begin() + static_cast<std::ptrdiff_t>(*next));
                continue;
            }
            if (rest.size() == 2 && all.size() == 2 && !std::ranges::contains(all, "x")) {
                work.letters.insert(work.letters.end(), all.begin(), all.end());
                std::ranges::move(rest, std::back_inserter(ordered));
                break;
            }
            const bool known = work.conditions.size() == 1 && all.empty();  // true or false
            if (!known) work.unsolved = std::move(all);
            work.letters.clear();
            return false;
        }
        work.conditions = std::move(ordered);
        return !work.letters.empty();
    }

    // Finds the lines that say what the y of other lines is: those such as y = x^2, and then those
    // such as 2x + y = 5.
    void find_curves_of_y(std::size_t count) {
        names_.y = true;
        const auto is_y = [](const Symbol& symbol) {
            return symbol.token.kind == TokenKind::Word && symbol.token.text == "y";
        };
        for (std::size_t i = 0; i < count; ++i) {
            const Work& work = work_[i];
            if (!work.starts_with_y) continue;
            if (!work.tokens.empty() &&
                std::ranges::any_of(symbols_of(work.tokens, names_, work.parameter), is_y)) {
                continue;
            }
            y_lines_.push_back(i);
        }
        names_.y = !y_lines_.empty();
        names_with_y_ = names_;
        names_with_y_.y = false;
        names_with_y_.variables.insert("y");
        std::vector<std::size_t> equations;
        for (std::size_t i = 0; i < count; ++i) {
            if (is_equation_in_y(i)) equations.push_back(i);
        }
        y_lines_.insert(y_lines_.end(), equations.begin(), equations.end());
        std::ranges::sort(y_lines_);
        for (const std::size_t i : y_lines_) defined_in_.emplace(curve_of_y(i), i);
        names_.y = !y_lines_.empty();
    }

    // Finds out whether line `i` is an equation with x and y, or one that starts with y =, and has
    // a y behind the = too. Returns whether it has a curve, because y is only to the first power.
    bool is_equation_in_y(std::size_t i) {
        Work& work = work_[i];
        if (std::ranges::contains(y_lines_, i) || work.fit || work.tokens.empty() ||
            !work.conditions.empty() || !lines_[i].problem.message.empty() ||
            !(work.equation || work.starts_with_y)) {
            return false;
        }
        std::vector<Token> left_tokens = work.tokens;
        std::vector<Token> right_tokens = work.right_tokens;
        if (work.starts_with_y) {  // y = 3 - x y
            right_tokens = std::exchange(
                left_tokens, {tokenize(lines_[i].text).tokens.front(), {TokenKind::End}});
        }
        auto left = read_expression(left_tokens, names_);
        auto right = read_expression(right_tokens, names_);
        if (!left || !right) return false;
        const auto uses = [&] {
            const std::array<const Expression*, 2> sides{left->get(), right->get()};
            return uses_of_all(sides);
        };
        if (work.equation && !uses().parameter) return false;  // 2y = 5
        if (std::ranges::contains(uses().functions, "y")) {
            left = read_expression(left_tokens, names_with_y_);
            right = read_expression(right_tokens, names_with_y_);
            if (!left || !right) return false;
            work.y_is_name = true;
        }
        if (!std::ranges::contains(
                work.starts_with_y ? uses_of(**right).variables : uses().variables, "y")) {
            return false;
        }
        const bool has_curve = work.range_tokens.empty() &&
                               !std::ranges::any_of(uses().functions, is_curve_of_y) &&
                               solved_for("y", *left, *right).has_value();
        lines_[i].kind = has_curve ? LineKind::Curve : LineKind::Equation;
        work.tokens = std::move(left_tokens);
        work.right_tokens = std::move(right_tokens);
        work.equation = !has_curve;
        work.starts_with_y = has_curve;
        work.solved_for_y = has_curve;
        return has_curve;
    }

    // The line that says what y is in line `i`.
    std::size_t y_line_of(std::size_t i) const {
        const std::optional<std::size_t> table = work_[i].table;
        const std::size_t place = table ? tables_[*table].maker.table().line() : i;
        const auto below = std::ranges::upper_bound(y_lines_, place);
        return below == y_lines_.begin() ? *below : *std::prev(below);
    }

    // Finds out what each column of the tables is. Each gets a line behind those of the sheet.
    void read_headings(const std::vector<PlacedTable>& tables) {
        const std::size_t first = lines_.size();
        for (const PlacedTable& placed : tables) {
            const TypedTable& typed = *placed.typed;
            tables_.push_back(
                {.maker = TableMaker(placed, angle_mode_), .first_line = lines_.size()});
            TableMaker& maker = tables_.back().maker;
            const std::vector<ProperHeading>& proper = headings_[tables_.size() - 1];
            for (std::size_t c = 0; c < proper.size(); ++c) {
                const Heading& heading = proper[c].heading;
                Column& column = maker.columns()[c];
                column.heading = proper[c].text;
                column.name = heading.name;
                column.note = with_raised_digits(heading.note);
                const bool calculated = !is_typed(typed, c) && !heading.formula.empty();
                column.kind = c == 0 && typed.steps() ? ColumnKind::Steps
                              : calculated            ? ColumnKind::Calculated
                                                      : ColumnKind::Typed;
                maker.places().emplace(name_inside(heading, c), c);
                // In a formula the first column is what x is in y = x^2, as in (x^2)' and y'.
                const std::string axis = calculated && c > 0 ? proper[0].heading.name : "";
                lines_.push_back(
                    {.text = heading.formula, .kind = LineKind::Number, .name = heading.name});
                work_.push_back({.parameter = axis,
                                 .table = tables_.size() - 1,
                                 .column = c,
                                 .calculated = calculated});
                if (lines_.size() - first > kMaxLines) {
                    wrong(lines_.size() - 1, "There are too many columns");
                    work_.back().state = State::Done;
                }
            }
        }
        curves_.resize(lines_.size());
        integrands_.resize(lines_.size());
        ans_line_.resize(lines_.size(), 0);
    }

    // ---- Second round: the expressions ----

    // The names that line `i` can use.
    const Names& names_of(std::size_t i) const {
        if (work_[i].fit) return work_[i].fit->names;
        if (work_[i].names) return *work_[i].names;
        if (work_[i].y_is_name) return names_with_y_;
        return work_[i].calculated ? tables_[*work_[i].table].names : names_;
    }

    // Reads an expression of line `i`.
    std::expected<ExpressionPtr, Problem> read(std::span<const Token> tokens, std::size_t i) const {
        return read(tokens, i, work_[i].parameter);
    }
    std::expected<ExpressionPtr, Problem> read(std::span<const Token> tokens, std::size_t i,
                                               std::string_view parameter) const {
        auto expression = read_expression(tokens, names_of(i), parameter);
        if (!expression) return expression;
        if (!y_lines_.empty()) {
            expression = with_curve_of_y(*expression, curve_of_y(y_line_of(i)));
        }
        return with_lists(*expression, list_places(i));
    }

    // ---- Lists (step 23) ----

    // Finds the columns without a name that a line can have a list of, as of t^2 in mean(t^2).
    void find_nameless_columns() {
        for (const TableNames& table : table_names_) {
            std::vector<NamelessColumn>& found = nameless_.emplace_back();
            if (!std::ranges::any_of(table.columns, is_nameless_column,
                                     &TableNames::Column::name)) {
                continue;
            }
            Names names = names_;
            for (const TableNames::Column& column : table.columns) {
                names.variables.insert(column.name);
            }
            found = nameless_columns(table, names);
        }
    }

    // Which columns the names in line `i` can mean.
    ListPlaces list_places(std::size_t i) const {
        const Work& work = work_[i];
        return {.tables = table_names_,
                .nameless = nameless_,
                .names = &names_,
                .line = work.table ? table_names_[*work.table].line : i,
                .own = work.calculated ? work.table : std::nullopt,
                .x_is_column = lines_[i].kind != LineKind::Function};
    }

    // v/2, where v is a column of a table and no line says what it is, is a list.
    std::expected<ExpressionPtr, Problem> with_columns_as_lists(const ExpressionPtr& e,
                                                                std::size_t i) const {
        if (table_names_.empty() || lines_[i].kind == LineKind::Function ||
            lines_[i].kind == LineKind::Curve) {
            return e;
        }
        const auto found = with_lists_outside(e, list_places(i));
        if (!found || *found == e || lines_[i].kind != LineKind::Variable) return found;
        // Where nothing says what m is, s = m t + b is more likely meant as a fit.
        const std::vector<std::string> others = uses_of(**found).variables;
        const bool known = std::ranges::all_of(
            others, [this](const std::string& name) { return names_.variables.contains(name); });
        return known ? *found : e;
    }

    // What to say where a list is, and a number should be.
    static Problem needs_a_number(const std::string& name) {
        return {.message = name.empty() ? "This is a list, but here a single number is needed"
                                        : name + " is a list, but here a single number is needed"};
    }

    static bool is_whole_line(const Expression& e) {
        return e.kind == Kind::Special && sheet::is_whole_line(e.special->id);
    }

    // The t of h'(t) and h(t)/2, if h(t) = … is on the sheet and nothing says what t is. Then it
    // can stand for any number, as the x of f'(x) does. "" if there is no such letter.
    std::string letter_of_functions(const Expression& e) const {
        if (uses_of(e).parameter) return "";
        std::string letter;
        bool several = false;
        const auto find = [&](const auto& self, const Expression& part) -> void {
            for (const ExpressionPtr& inside : part.parts) self(self, *inside);
            if (part.kind != Kind::Call) return;
            const DerivativeName name = split_derivative_name(part.name);
            if (is_curve_of_y(name.function) && name.order == 0) return;  // y(t) can be y times t
            const std::string& argument = part.parts[0]->name;
            const auto function = defined_in_.find(std::string(name.function));
            if (!is_free_name(*part.parts[0]) || function == defined_in_.end()) return;
            const Work& definition = work_[function->second];
            if (definition.fit || definition.parameter != argument) return;
            several = several || (!letter.empty() && letter != argument);
            letter = argument;
        };
        find(find, e);
        // In y - h(t), beside a table with the columns t and y, t is that column.
        const bool is_call = e.kind == Kind::Call;
        return several || (!is_call && is_column_somewhere(letter)) ? "" : letter;
    }
    // Whether an expression is only a name that no line gives a value.
    bool is_free_name(const Expression& e) const {
        return (e.kind == Kind::Variable || e.kind == Kind::NamedList) &&
               !names_.variables.contains(e.name);
    }

    void read_right_side(std::size_t i) {
        Work& work = work_[i];
        if (work.fit) return read_fit(i);
        if (work.random) return read_numbers(i);
        if (!work.system.empty()) return read_system(i);
        if (work.tokens.empty() || !work.letters.empty()) return;
        if (work.solved_for_y) return read_equation_in_y(i);
        if (work.equation) return read_equation(i);
        if (work.are_points) return read_points(i);
        Line& line = lines_[i];
        if (line.kind == LineKind::Number && goes_on(work.tokens.front().kind)) {
            work.tokens.insert(work.tokens.begin(), {TokenKind::Word, "Ans"});
        }
        auto expression = read(work.tokens, i);
        if (expression && (line.kind == LineKind::Number || work.starts_with_y)) {
            std::string letter = letter_of_functions(**expression);
            if (!letter.empty()) {
                work.parameter = std::move(letter);
                if (line.kind == LineKind::Number) line.kind = LineKind::Curve;
                expression = read(work.tokens, i);
            }
        }
        if (expression) expression = with_columns_as_lists(*expression, i);
        if (!expression) return set_problem(i, expression.error());
        work.expression = *expression;
        const Uses uses = uses_of(**expression);
        if (line.kind == LineKind::Number && uses.parameter) line.kind = LineKind::Curve;
        line.formula = formula_of_line(i);
        if (uses.integral && line.has_curve()) {
            work.expression.reset();  // nothing to calculate
            return wrong(i, line.kind == LineKind::Function
                                ? "An integral cannot be used in a function yet"
                                : "An integral cannot be used in a curve yet");
        }
    }

    // 2x + y = 5, whose curve is that of y = 5 - 2x.
    void read_equation_in_y(std::size_t i) {
        Work& work = work_[i];
        if (!read_sides(i)) return;
        const auto y = solved_for("y", work.expression, work.right);
        const std::array<const Expression*, 2> sides{work.expression.get(), work.right.get()};
        const Uses uses = uses_of_all(sides);
        work.names_in_order = uses.variables;
        lines_[i].formula = row({formula_of(*work.expression), sign("="), formula_of(*work.right)});
        work.right.reset();
        work.expression = y && !uses.integral ? *y : nullptr;
        if (uses.integral) return wrong(i, "An integral cannot be used in a curve yet");
        if (!y) wrong(i, why_not_solved(y.error()).message);
    }
    // What to say to an equation with x and y that cannot be drawn.
    static Problem why_not_solved(const NotSolvedFor& why) {
        switch (why.reason) {
            case NotSolvedFor::Reason::Cancels:
                return {.message = "y cancels out in this equation. Write it without y"};
            case NotSolvedFor::Reason::TooLong:
                return {.message = "This takes too long to calculate"};
            default:
                return {.message =
                            "Only equations with y to the first power can be drawn yet. "
                            "Write it as y = …",
                        .from = why.part->from,
                        .to = why.part->to};
        }
    }

    // Its sides were read when it was found out that it is a fit.
    void read_fit(std::size_t i) {
        const FitLine& fit = *work_[i].fit;
        if (fit.problem) return set_problem(i, *fit.problem);
        work_[i].expression = fit.right;
        lines_[i].formula = row({left_formula(fit), sign(fit.tilde ? "∼" : "="),
                                 formula_of(*with_formulas(fit.right, fit.nameless))});
    }
    static Formula left_formula(const FitLine& fit) {
        Formula left = formula_of(*with_formulas(fit.left, fit.nameless));
        if (!fit.called) return left;
        return row({std::move(left), parentheses(name_formula(fit.parameter))});
    }

    // The numbers of X ~ N(100, 15).
    void read_numbers(std::size_t i) {
        Work& work = work_[i];
        const RandomLine& random = *work.random;
        const DistributionName& distribution = *random.distribution;
        const std::size_t count = stats::count_of_numbers(distribution.kind);
        std::vector<ExpressionPtr> numbers;
        std::vector<Formula> parts;
        for (const std::vector<Token>& tokens : random.numbers) {
            if (tokens.size() == 1) {  // N(100, )
                return unfinished(i, needs_numbers(distribution));
            }
            const auto number = read(tokens, i);
            if (!number) return set_problem(i, number.error());
            if (uses_of(**number).parameter) {
                return wrong(i,
                             std::format("x has no value here. Use another letter, as in {}(a)",
                                         distribution.name),
                             tokens.front().from, tokens[tokens.size() - 2].to);
            }
            if (!parts.empty()) parts.push_back({.kind = FormulaKind::Number, .text = ", "});
            parts.push_back(formula_of(**number));
            numbers.push_back(*number);
        }
        if (numbers.size() != count) {
            const bool more = random.closed || random.numbers.size() > count;
            return more ? wrong(i, needs_numbers(distribution))
                        : unfinished(i, needs_numbers(distribution));
        }
        const std::string_view shown = distribution.shown.substr(0, distribution.shown.find('('));
        lines_[i].formula = row({name_formula(random.name), sign("∼"), chance_formula(shown),
                                 parentheses(row(std::move(parts)))});
        work.numbers = std::move(numbers);
        if (is_variance(i)) {
            const ExpressionPtr& root = work.numbers[1]->parts[0];
            work.numbers[1] = is_plain_number(*root)
                                  ? root
                                  : std::make_shared<const Expression>(
                                        Expression{.kind = Kind::Builtin,
                                                   .from = work.numbers[1]->from,
                                                   .to = work.numbers[1]->to,
                                                   .builtin = expr::find_builtin("abs"),
                                                   .parts = {root}});
        }
    }

    // N(100, 15^2) gives the variance, as textbooks do.
    bool is_variance(std::size_t i) const {
        const Work& work = work_[i];
        if (work.random->distribution->kind != stats::DistributionKind::Normal) return false;
        const Expression& second = *work.numbers[1];
        return second.kind == Kind::Power && second.parts[1]->kind == Kind::Number &&
               second.parts[1]->value == 2;
    }

    // The sides of P(X < a) = 0.95, where a is the parameter; and if a is in the numbers of X, as
    // in X ~ N(a, 15), these too.
    void read_conditions(std::size_t i) {
        Work& work = work_[i];
        work.expression.reset();
        std::vector<Formula> parts;
        for (WrittenEquation& condition : work.conditions) {
            const std::string parameter = condition.letter.empty() ? "x" : condition.letter;
            const auto left = read(condition.left_tokens, i, parameter);
            const auto right = read(condition.right_tokens, i, parameter);
            if (!left || !right) {
                work.letters.clear();
                return set_problem(i, !left ? left.error() : right.error());
            }
            condition.left = *left;
            condition.right = *right;
            const std::array<const Expression*, 2> sides{left->get(), right->get()};
            for (const std::string& name : uses_of_all(sides).randoms) {
                const auto line = defined_in_.find(name);
                if (line == defined_in_.end()) continue;
                std::vector<ExpressionPtr> numbers = work_[line->second].numbers;
                bool changes = condition.letter.empty();
                for (ExpressionPtr& number : numbers) {
                    const ExpressionPtr named = with_letter(number, condition.letter);
                    changes = changes || named != number;
                    number = named;
                }
                if (changes) condition.randoms.emplace(name, std::move(numbers));
            }
            if (!parts.empty()) parts.push_back({.kind = FormulaKind::Number, .text = ", "});
            parts.push_back(formula_of(**left));
            parts.push_back(sign("="));
            parts.push_back(formula_of(**right));
        }
        lines_[i].unknown = work.letters.front();
        if (work.letters.size() > 1 && !work.range_tokens.empty()) {
            work.letters.clear();
            return wrong(i, "A range can only follow one condition");
        }
        if (!work.range_tokens.empty()) {
            work.parameter = work.letters.front();
            if (!read_range(i)) return work.letters.clear();
            parts.push_back({.kind = FormulaKind::Number, .text = ", "});
            parts.push_back(*work.range_formula);
        }
        work.expression = work.conditions.front().left;
        lines_[i].formula = row(std::move(parts));
    }

    // The expression, where the variable `letter` is the parameter.
    static ExpressionPtr with_letter(const ExpressionPtr& e, const std::string& letter) {
        if (e->kind == Kind::Variable && e->name == letter) {
            Expression parameter = *e;
            parameter.kind = Kind::Parameter;
            return std::make_shared<const Expression>(std::move(parameter));
        }
        const std::size_t count = e->kind == Kind::Call ? 1 : e->parts.size();
        return with_parts(
            e, count, [&letter](const ExpressionPtr& part) { return with_letter(part, letter); });
    }

    void read_points(std::size_t i) {
        Work& work = work_[i];
        const std::string& name = lines_[i].name;
        std::vector<Formula> parts;
        if (!name.empty()) parts.push_back(name_formula(name));
        if (!name.empty() && !work.like_a_call) parts.push_back(sign("="));
        for (const Pair& pair : work.pairs) {
            std::array<ExpressionPtr, 2> read_ones;
            for (const std::size_t k : {0U, 1U}) {
                const auto expression = read(k == 0 ? pair.x : pair.y, i);
                if (expression && !uses_of(**expression).parameter) {
                    read_ones[k] = *expression;
                    continue;
                }
                if (!expression) return set_problem(i, expression.error());
                return wrong(i, "x has no value here. Use another letter, as in (a, a^2)");
            }
            if (!work.coordinates.empty()) {
                parts.push_back({.kind = FormulaKind::Number, .text = ", "});
            }
            parts.push_back(parentheses(row({formula_of(*read_ones[0]),
                                             {.kind = FormulaKind::Number, .text = ", "},
                                             formula_of(*read_ones[1])})));
            work.coordinates.push_back(std::move(read_ones));
        }
        if (lines_[i].problem.message.empty()) lines_[i].formula = row(std::move(parts));
    }

    // Reads the formula of a column.
    void read_column(std::size_t i) {
        Work& work = work_[i];
        TableWork& table = tables_[*work.table];
        if (work.column == 0) {
            table.names = names_;
            for (const auto& [name, column] : table.maker.places()) {
                table.names.variables.insert(name);
            }
        }
        Column& column = table.maker.columns()[work.column];
        if (lines_[i].text.empty()) {
            column.formula = name_formula(column.name);
            return;
        }
        const Tokens tokens = tokenize(lines_[i].text);
        std::expected<ExpressionPtr, Problem> expression =
            read_expression(tokens.tokens, table.names, work.parameter);
        if (tokens.problem) expression = std::unexpected(*tokens.problem);
        column.formula = expression ? low_formula_of(**expression)
                                    : Formula{.kind = FormulaKind::Text, .text = lines_[i].text};
        if (!column.name.empty()) {
            column.formula = row({name_formula(column.name), sign("="), std::move(column.formula)});
        }
        if (!work.calculated) return;  // it only says what was typed
        if (!expression) return set_problem(i, expression.error());
        if (uses_of(**expression).integral) {
            return wrong(i, "An integral cannot be used in a column yet");
        }
        if (const std::string* const name = derived_column(**expression, table.maker.places())) {
            return wrong(i,
                         std::format("The derivative of {0} is not known, because {0} is a column",
                                     shown_name(*name)));
        }
        work.tokens = tokens.tokens;
        // t^2 can be a column that was typed.
        std::vector<NamelessColumn> nameless =
            nameless_columns(table_names_[*work.table], table.names);
        std::erase_if(nameless, [&](const NamelessColumn& c) {
            return !table_names_[*work.table].columns[c.column].typed;
        });
        work.expression = with_columns(*expression, nameless);
        if (!y_lines_.empty()) {
            work.expression = with_curve_of_y(work.expression, curve_of_y(y_line_of(i)), true);
        }
        const auto listed = with_lists(work.expression, list_places(i));
        if (listed) {
            work.expression = *listed;
        } else {
            work.expression.reset();  // nothing to calculate
            set_problem(i, listed.error());
        }
    }

    // The column v of (v^2)', which is not the first one, or null.
    static const std::string* derived_column(const Expression& e, const ColumnPlaces& columns,
                                             bool inside = false) {
        if (inside && e.kind == Kind::Variable && columns.contains(e.name)) return &e.name;
        inside = inside || e.kind == Kind::Derivative;
        for (const ExpressionPtr& part : e.parts) {
            if (const std::string* const found = derived_column(*part, columns, inside)) {
                return found;
            }
        }
        return nullptr;
    }

    // Whether a line that starts with this goes on from the result above. Not so with -: -2 is a
    // number.
    static bool goes_on(TokenKind kind) {
        return kind == TokenKind::Plus || kind == TokenKind::Times || kind == TokenKind::Divide ||
               kind == TokenKind::Caret;
    }

    Formula formula_of_line(std::size_t i) const {
        const Line& line = lines_[i];
        const Work& work = work_[i];
        if (work.equation) {
            std::vector<Formula> parts{formula_of(*work.expression), sign("="),
                                       formula_of(*work.right)};
            if (work.range_formula) {
                parts.push_back({.kind = FormulaKind::Number, .text = ", "});
                parts.push_back(*work.range_formula);
            }
            return row(std::move(parts));
        }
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
        const bool nothing = !work.expression && work.coordinates.empty() && !work.table &&
                             work.numbers.empty() && work.system.empty();
        if (work.state == State::Done || nothing) return;
        work.state = State::Active;
        active_.push_back(i);
        if (work.table) {
            calculate_column(i);
        } else if (work.are_points && !lines_[i].problem.message.empty()) {
            place_first_points(i);
        } else if (fill_in(i)) {
            work.radians = is_in_radians(expressions_of(i), i);
            find_result(i);
            const bool can_have_hint =
                lines_[i].problem.message.empty() && !work.fit && work.letters.empty();
            if (can_have_hint) lines_[i].hint = vector_hint(i);
            if (can_have_hint && !lines_[i].hint) lines_[i].hint = angle_hint(i);
        }
        active_.pop_back();
        work.state = State::Done;
    }

    // Finds the values of all the names in line `i`. Returns false if one has none; then the line
    // says so.
    //
    // One line can need another 1000 times in a row, so what this calls to get there, up to
    // calculate(), has to be small: the messages are made by functions of their own.
    bool fill_in(std::size_t i) {
        if (!find_transposed(i)) return false;
        const Uses uses = uses_of_line(i);
        return are_defined(i, uses) && are_calculated(i, uses);
    }

    // The T of A^T stands for the transposed matrix if A is one, and if nothing is called T. That
    // is known only when A is calculated. Returns false if that gives no value.
    bool find_transposed(std::size_t i) {
        Work& work = work_[i];
        const auto has_t = [](const ExpressionPtr& e) {
            return e && find_variable(*e, kTransposed) != nullptr;
        };
        if (!has_t(work.expression) && !has_t(work.right)) return true;
        const ColumnPlaces* const columns = columns_of(i);
        const auto is_known = [&](const std::string& name) {
            return names_.variables.contains(name) || is_letter_of(i, name) ||
                   (columns != nullptr && columns->contains(name));
        };
        const Uses uses = uses_of_line(i);
        if (is_known(std::string(kTransposed))) return true;
        for (const std::string& name : uses.variables) {
            if (name != kTransposed && !is_known(name)) return true;  // are_defined() says so
        }
        for (const std::string& name : uses.variables) {
            const auto line = defined_in_.find(name);
            if (line != defined_in_.end() && !need(i, line->second, name)) return false;
        }
        if (uses.ans && !find_ans(i)) return false;
        work.expression = with_transposed(work.expression, values_);
        if (work.right) work.right = with_transposed(work.right, values_);
        return true;
    }

    // If nothing says what A is, and A is a name for a matrix, the T of A^T needs no value. That of
    // T(2) and of a column T^2 does.
    void leave_out_raised_t(std::size_t i, std::vector<std::string>& undefined) const {
        bool found = false;
        const auto is_raised = [&](const auto& self, const Expression& e) -> bool {
            if (e.kind == Kind::Variable) return e.name != kTransposed;
            if (e.kind == Kind::Call && split_derivative_name(e.name).function == kTransposed) {
                return false;
            }
            const bool raised = e.kind == Kind::Power && e.parts[1]->kind == Kind::Variable &&
                                e.parts[1]->name == kTransposed &&
                                std::ranges::any_of(undefined, [&e](const std::string& name) {
                                    return name != kTransposed && name[0] >= 'A' &&
                                           name[0] <= 'Z' &&
                                           find_variable(*e.parts[0], name) != nullptr;
                                });
            found = found || raised;
            return std::ranges::all_of(
                std::span(e.parts).first(raised ? 1 : e.parts.size()),
                [&self](const ExpressionPtr& part) { return self(self, *part); });
        };
        for (const Expression* const e : expressions_of(i)) {
            if (!is_raised(is_raised, *e)) return;
        }
        if (found) std::erase(undefined, kTransposed);
    }

    // Whether a line, a table or line `i` itself says what each of the names is.
    bool are_defined(std::size_t i, const Uses& uses) {
        // Not for L = [1, x]: a function cannot have such a value either, which is said later.
        if (lines_[i].kind == LineKind::Variable && uses.parameter &&
            value_kind(*work_[i].expression) == ValueKind::Number) {
            set_problem(i, not_a_name(i, lines_[i].name, "x"));
            return false;
        }
        if (work_[i].unsolved) {
            set_problem(i, why_unsolved(i));
            return false;
        }
        for (const std::string& name : uses.randoms) {
            if (names_.randoms.contains(name) || is_standard_normal(name)) continue;
            set_problem(
                i, {.message = shown_name(name) + " has no distribution yet", .unfinished = true});
            lines_[i].added = name + " ~ N(0, 1)";
            return false;
        }
        const ColumnPlaces* const columns = columns_of(i);
        const auto is_column = [columns](const std::string& name) {
            return columns != nullptr && columns->contains(name);
        };
        std::vector<std::string> undefined;
        for (const std::string& name : uses.variables) {
            if (is_column(name) || is_letter_of(i, name)) continue;
            if (!names_.variables.contains(name)) undefined.push_back(name);
        }
        const auto defined = [this](const std::string& name) {  // f' is defined with f
            const std::string_view function = split_derivative_name(name).function;
            return names_.functions.contains(function) || is_curve_of_y(function);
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
            leave_out_raised_t(i, undefined);
            if (work_[i].solved_for_y) {  // the a, b and c of a x + b y = c, and not c, a and b
                const std::vector<std::string>& typed = work_[i].names_in_order;
                std::ranges::sort(undefined, {}, [&typed](const std::string& name) {
                    return std::ranges::find(typed, name) - typed.begin();
                });
            }
            if (work_[i].equation && uses.parameter && std::ranges::contains(undefined, "y")) {
                set_problem(i, why_not_drawn(i));
                return false;
            }
            set_problem(i, not_defined(i, undefined, only_variables));
            const auto has_no_line = [this](const std::string& name) {
                return cannot_be_defined(name) || is_column_somewhere(name);
            };
            if (only_variables && std::ranges::none_of(undefined, has_no_line)) {
                lines_[i].missing = shown_names(std::move(undefined));
            }
            return false;
        }
        for (const std::vector<std::string>* names : {&uses.variables, &uses.functions}) {
            const bool are_functions = names == &uses.functions;
            for (const std::string& called : *names) {
                const std::string name(split_derivative_name(called).function);
                // With a column T, T is that column, but T(r) is the curve of a fit.
                if (!are_functions && (is_column(name) || is_letter_of(i, name))) continue;
                if (!defined_twice_.contains(name)) continue;
                const std::string shown = shown_name(name);
                wrong(i, are_functions
                             ? std::format("{0} has two curves, because two lines fit {0}", shown)
                             : shown + " has two values, because two lines look for it");
                return false;
            }
        }
        return true;
    }

    // What to say to line `i`, such as f = x^2, which most likely is the function `name`(letter).
    Problem not_a_name(std::size_t i, std::string_view name, std::string_view letter) const {
        const Token left = tokenize(lines_[i].text).tokens.front();
        return {.message = std::format("For a function, write {}({}) = …", shown_name(name),
                                       shown_name(letter)),
                .from = left.from,
                .to = left.to,
                .instead = std::format("{}({})", name, letter)};
    }

    // What to say to equation `i`, which has both x and y.
    Problem why_not_drawn(std::size_t i) const {
        const Work& work = work_[i];
        if (work.range_formula) {
            return {.message =
                        "A curve cannot have a range yet. Leave out what is after the comma"};
        }
        const auto y = solved_for("y", work.expression, work.right);
        if (!y) return why_not_solved(y.error());
        return {.message = "An equation with both y and y' cannot be drawn yet"};
    }

    // Calculates the lines of the names, which are all defined.
    bool are_calculated(std::size_t i, const Uses& uses) {
        const ColumnPlaces* const columns = columns_of(i);
        const auto is_column = [columns](const std::string& name) {
            return columns != nullptr && columns->contains(name);
        };
        for (const std::string& name : uses.randoms) {
            const auto line = defined_in_.find(name);
            if (line == defined_in_.end() || finds_numbers_of(i, name)) continue;
            if (!need(i, line->second, name)) return false;
        }
        const bool in_table = work_[i].calculated || work_[i].fit;
        if (uses.parameter && in_table && !need(i, line_of_column(i, 0))) return false;
        for (const std::string& name : uses.variables) {
            if (is_letter_of(i, name)) continue;
            const std::size_t other =
                is_column(name) ? line_of_column(i, columns->at(name)) : defined_in_.at(name);
            // A column without a name is called by its formula.
            if (!need(i, other, is_nameless_column(name) ? lines_[other].text : name)) return false;
        }
        for (const std::string& name : uses.functions) {
            if (is_curve_of_y(name)) lines_[i].y_line = y_line_of(i);
            if (split_derivative_name(name).order > 0) {
                if (!derive(i, name)) return false;
            } else if (!need(i, defined_in_.at(name), name)) {
                return false;
            }
        }
        for (const ColumnCode code : uses.columns) {
            if (!need_column(i, code)) return false;
        }
        if (uses.ans && work_[i].table) {
            wrong(i, "Ans is only for lines, not for tables");
            return false;
        }
        return !uses.ans || find_ans(i);
    }

    // Calculates a column that line `i` uses as a list. Returns false if it has no numbers; then
    // the line says why.
    bool need_column(std::size_t i, ColumnCode code) {
        const TableWork& table = tables_[code.table];
        const std::vector<Column>& columns = table.maker.table().columns();
        // The steps say how many rows there are.
        if (columns[0].kind == ColumnKind::Steps && !need(i, table.first_line)) return false;
        const std::string title = table_names_[code.table].title(code.column);
        if (!need(i, table.first_line + code.column, title)) return false;
        if (columns[code.column].kind == ColumnKind::Words) {
            wrong(i, title + " has no numbers");
            return false;
        }
        if (values_.columns.contains(code)) return true;
        const std::span<const double> numbers = table.maker.table().values(code.column);
        values_.columns.emplace(
            code, std::make_shared<const ListValues>(ListValues{
                      .numbers = {numbers.begin(), numbers.end()}, .table = code.table}));
        return true;
    }

    // Z is N(0, 1) without a line that says so.
    bool is_standard_normal(std::string_view name) const {
        return is_random(name, names_) && !names_.randoms.contains(name);
    }

    // Whether line `i` says what a number of the random variable `name` is, as P(X < 120) = 0.9
    // does if X ~ N(100, s).
    bool finds_numbers_of(std::size_t i, const std::string& name) const {
        return std::ranges::any_of(work_[i].conditions, [&name](const WrittenEquation& condition) {
            return condition.randoms.contains(name);
        });
    }

    // What to say to P(X < 5) = 0.1 if neither m nor s of X ~ N(m, s) has a value.
    Problem why_unsolved(std::size_t i) const {
        const Work& work = work_[i];
        const std::vector<std::string> names = shown_names(*work.unsolved);
        if (names.empty()) {
            return {.message = "There are more conditions here than letters without a value"};
        }
        std::string message = listed(names) + " are not defined";
        if (names.size() == 2 && work.conditions.size() == 1) {
            message +=
                ". To find both, add a second condition, as in P(X < 5) = 0.1, P(X > 9) = 0.3";
        }
        return {.message = std::move(message), .unfinished = true};
    }

    // The columns that the names in line `i` can mean, or null if they are those of the sheet.
    const ColumnPlaces* columns_of(std::size_t i) const {
        const bool in_table = work_[i].calculated || work_[i].fit;
        return in_table ? &tables_[table_of(i)].maker.places() : nullptr;
    }
    // The table that line `i` belongs to, as a column of it or because it fits a formula to it.
    std::size_t table_of(std::size_t i) const {
        return work_[i].fit ? work_[i].fit->table : *work_[i].table;
    }
    // The line of a column of that table.
    std::size_t line_of_column(std::size_t i, std::size_t column) const {
        return tables_[table_of(i)].first_line + column;
    }
    // Whether line `i` finds out what this letter is: as a fit, as P(X < a) = 0.95, or as a system
    // of equations.
    bool is_letter_of(std::size_t i, std::string_view name) const {
        const Work& work = work_[i];
        return std::ranges::contains(work.fit ? work.fit->letters : work.letters, name) ||
               std::ranges::contains(work.unknowns, name);
    }

    // Makes f' (or f'', and so on), which line `i` uses: the derivative of f as it is prepared, so
    // that it can be calculated. Returns false if there is none; then line `i` says why.
    bool derive(std::size_t i, const std::string& name) {
        const DerivativeName split = split_derivative_name(name);
        const std::string function(split.function);
        if (!need(i, defined_in_.at(function), function)) return false;
        if (values_.functions.contains(name)) return true;
        const std::string previous = name.substr(0, name.size() - 1);
        if (split.order > 1 && !derive(i, previous)) return false;
        const std::optional<Prepared> found =
            prepared_derivative(values_.functions.at(previous).expression, angle_mode_);
        if (!found) {
            wrong(i, std::format("The derivative of {} takes too long to calculate",
                                 shown_function(function)));
            return false;
        }
        values_.functions.emplace(name, *found);
        return true;
    }

    // An expression of a line, ready to calculate. Its names have their values, and its lists are
    // calculated already. An error if that takes too long, or if its value is a list itself.
    std::expected<Prepared, Problem> ready(const Expression& expression,
                                           const ColumnPlaces& columns = {}) const {
        return ready(expression, values_, columns);
    }
    std::expected<Prepared, Problem> ready(const Expression& expression, const Values& values,
                                           const ColumnPlaces& columns = {}) const {
        auto prepared = with_names(expression, values, columns);
        if (prepared && has_matrices(*prepared->expression)) {
            const auto found =
                without_matrices(prepared->expression, values, angle_mode_, integrals());
            if (!found) return std::unexpected(found.error());
            if (found->matrix) return std::unexpected(not_a_number(*found));
            prepared = measured(found->expression);
        }
        if (!prepared || !has_lists(*prepared->expression)) return prepared;
        const auto found = without_lists(prepared->expression, values, angle_mode_, integrals());
        if (!found) return std::unexpected(found.error());
        if (!found->expression) return std::unexpected(needs_a_number(found->name));
        return measured(found->expression);
    }
    static std::expected<Prepared, Problem> measured(const ExpressionPtr& expression) {
        Prepared prepared = measure(expression);
        if (prepared.steps <= kMaxSteps && prepared.depth <= kMaxDepth) return prepared;
        return std::unexpected(Problem{.message = "This takes too long to calculate"});
    }
    // The same, but it can still have lists in it.
    std::expected<Prepared, Problem> with_names(const Expression& expression, const Values& values,
                                                const ColumnPlaces& columns = {}) const {
        Prepared prepared = prepare(expression, values, columns);
        if (prepared.steps > kMaxSteps || prepared.depth > kMaxDepth) {
            return std::unexpected(Problem{.message = "This takes too long to calculate"});
        }
        const ExpressionPtr derived = with_derivatives(
            with_products(prepared.expression, values), [this](const ExpressionPtr& e) {
                const std::optional<Prepared> found = prepared_derivative(e, angle_mode_);
                return found ? found->expression : nullptr;
            });
        if (!derived) {
            return std::unexpected(
                Problem{.message = "This derivative takes too long to calculate"});
        }
        const ExpressionPtr found =
            prepared.complex ? with_real_constants(derived, angle_mode_) : derived;
        if (found == prepared.expression) return prepared;
        return measured(found);
    }
    // Puts the values of the integrals in the expressions of a list.
    WithIntegrals integrals() const {
        return [this](const ExpressionPtr& e) {
            std::optional<LineIntegral> none;
            return with_integrals(e, none);
        };
    }

    // An expression of a line as a textbook writes it, with 2x for (x^2)'. Null if it is too long.
    ExpressionPtr written(const ExpressionPtr& expression) const {
        return with_derivatives(with_typed_numbers(expression), [this](const ExpressionPtr& e) {
            return derivative(e, angle_mode_, &values_).value_or(nullptr);
        });
    }

    // The expression, where each P(X < x) has the numbers of X as they are typed: its derivative is
    // normalpdf(x, m, 15) then.
    ExpressionPtr with_typed_numbers(const ExpressionPtr& e) const {
        const ExpressionPtr changed =
            with_parts(e, e->parts.size(),
                       [this](const ExpressionPtr& part) { return with_typed_numbers(part); });
        if (e->kind != Kind::Special || !is_about_random(*e) || distribution_kind(*e)) {
            return changed;
        }
        Expression copy = *changed;
        const auto line = defined_in_.find(e->name);
        if (line == defined_in_.end()) {  // Z
            copy.distribution = stats::DistributionKind::Normal;
            for (const std::string_view number : {"0", "1"}) {
                copy.parts.push_back(std::make_shared<const Expression>(
                    Expression{.value = number == "1" ? 1.0 : 0.0, .name = std::string(number)}));
            }
        } else {
            const Work& work = work_[line->second];
            copy.distribution = work.random->distribution->kind;
            copy.parts.insert(copy.parts.end(), work.numbers.begin(), work.numbers.end());
        }
        return std::make_shared<const Expression>(std::move(copy));
    }

    // f'(x) and (x^3 - a x)' show the derivative as a formula, such as 3x^2 - a.
    void show_derivative(std::size_t i) {
        const Expression& expression = *work_[i].expression;
        ExpressionPtr shown;
        if (expression.kind == Kind::Derivative) {
            shown = written(work_[i].expression);
        } else if (expression.kind == Kind::Call && expression.parts[0]->kind == Kind::Parameter &&
                   split_derivative_name(expression.name).order > 0) {
            shown = written_derivative(expression.name);
            if (shown) shown = with_parameter(shown, expression.parts[0]->name);
        }
        // For max(L x)' there is a curve, but no formula.
        if (!shown || has_derivative(*shown)) return;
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
            split.order == 1
                ? written(work_[defined_in_.at(std::string(split.function))].expression)
                : written_derivative(name.substr(0, name.size() - 1));
        ExpressionPtr result =
            source ? derivative(source, angle_mode_, &values_).value_or(nullptr) : nullptr;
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

    // Whether a table has a column with this name.
    bool is_column_somewhere(std::string_view name) const {
        return std::ranges::any_of(
            table_names_, [name](const TableNames& table) { return table.find(name).has_value(); });
    }

    // Whether the graph shows the other columns of a table over this one: there, t is x.
    bool is_axis_somewhere(std::string_view name) const {
        return std::ranges::any_of(
            table_names_, [name](const TableNames& table) { return table.axis() == name; });
    }

    // Line `i` as a curve, if it is one with x in the place of the column `t`: "v'(x)" for "v'(t)".
    // Empty if it is none.
    std::string as_curve(std::size_t i, const std::string& t) const {
        const Line& line = lines_[i];
        const Work& work = work_[i];
        const bool can_be_curve = line.kind == LineKind::Number ||
                                  line.kind == LineKind::Variable || line.kind == LineKind::List ||
                                  line.has_curve();
        if (!can_be_curve || work.equation || work.are_points || !work.expression) return "";
        if (work.expression->parts.empty()) return "";  // only t
        if (uses_of_line(i).parameter) return "";
        std::vector<const Expression*> places;
        const auto find = [&](const auto& self, const Expression& e) -> void {
            const bool named = e.kind == Kind::Variable || e.kind == Kind::NamedList;
            if (named && e.name == t) places.push_back(&e);
            for (const ExpressionPtr& part : e.parts) self(self, *part);
        };
        find(find, *work.expression);
        std::ranges::sort(places, std::ranges::greater(), &Expression::from);
        std::string text = line.text;
        for (const Expression* const e : places) {
            if (e->to <= e->from || e->to > text.size()) return "";
            text.replace(e->from, e->to - e->from, "x");
        }
        return places.empty() ? "" : text;
    }

    // What to say to line `i`, which uses a column but fits nothing to a table. `names` have no
    // value.
    Problem no_single_value(std::size_t i, const std::vector<std::string>& names,
                            const std::string& column) const {
        const Line& line = lines_[i];
        const Work& work = work_[i];
        Problem problem{
            .message = shown_name(column) + " is a column of a table, so it has no single value",
            .unfinished = true};
        // T^2 is most likely the start of T^2 = k L.
        problem.can_wait = line.kind == LineKind::Number || line.has_curve();
        const auto is_column = [this](const std::string& name) {
            return is_column_somewhere(name);
        };
        if (line.kind == LineKind::Variable && !std::ranges::all_of(names, is_column)) {
            // s = m t + b, where the columns are t and v
            const Token name = tokenize(line.text).tokens.front();
            problem.message = shown_name(line.name) + " is not a column of a table";
            problem.from = name.from;
            problem.to = name.to;
        } else if (work.equation && work.expression && work.right) {
            // 1/f = 1/u + 1/v
            const auto without_value = [&names](const Expression& side) {
                std::vector<std::string> found = uses_of(side).variables;
                std::erase_if(found, [&names](const std::string& name) {
                    return !std::ranges::contains(names, name);
                });
                return found;
            };
            const std::vector<std::string> left = without_value(*work.expression);
            const std::vector<Token> tokens = tokenize(line.text).tokens;
            const Token* const equals = &tokens[first_sign(tokens, TokenKind::Equals)];
            if (left.empty() || std::ranges::any_of(left, is_column) ||
                equals->kind == TokenKind::End) {
                return problem;
            }
            if (!std::ranges::all_of(without_value(*work.right), is_column)) {  // 2s = m t + b
                const Expression* const found = find_variable(*work.expression, left.front());
                problem.message = shown_name(left.front()) + " is not a column of a table";
                problem.from = found->from;
                problem.to = found->to;
                return problem;
            }
            const std::string_view text = line.text;
            problem.message =
                std::format("To find {}, write it after the =", listed(shown_names(left)));
            problem.instead = std::format("{} = {}", trimmed_cell(text.substr(equals->to)),
                                          trimmed_cell(text.substr(0, equals->from)));
            problem.to = text.size();
        } else if (names.size() == 1 && is_axis_somewhere(column)) {
            problem.instead = as_curve(i, column);
            if (!problem.instead.empty()) problem.to = line.text.size();
        }
        return problem;
    }

    // What a name that no line defines is most likely meant as: x^2 for x2, and a(10) for a_10 if
    // there is a function a. "" for other names. But the v0 of h(t) = v0 t - 4.9t^2 is not v(0):
    // most likely v is h'.
    std::string written_better(std::size_t i, const std::string& name) const {
        const NameParts parts = parts_of_name(name);
        const std::string function(parts.main);
        if (!parts.lowered.empty() && names_.functions.contains(function) &&
            lines_[i].name.empty()) {
            return std::format("{}({})", function, parts.lowered);
        }
        return looks_like_power(name) ? std::format("{}^{}", name[0], name[1]) : "";
    }

    // The function that line `i` defines, if it is v = h'(t) or a_n = 3 + 4(n - 1): v and a. Only
    // `letter` has no value there. "" for other lines.
    std::string function_of_name(std::size_t i, const std::string& letter) const {
        const Line& line = lines_[i];
        if (line.kind != LineKind::Variable || !work_[i].expression) return "";
        const NameParts parts = parts_of_name(line.name);
        const std::string sequence(parts.main);
        if (parts.lowered == letter && !defined_in_.contains(sequence) && sequence != "x" &&
            sequence != "y" && find_known_name(sequence) == nullptr) {
            return sequence;
        }
        return letter_of_functions(*work_[i].expression) == letter ? line.name : "";
    }

    // What to say to names in line `i` that no line defines, of which some are functions if not
    // `only_variables`.
    Problem not_defined(std::size_t i, const std::vector<std::string>& names,
                        bool only_variables) const {
        Problem problem{.unfinished = true};
        const std::string& name = names.front();
        const Work& work = work_[i];
        const auto column = std::ranges::find_if(names, [this](const std::string& other) {
            return other != "x" && other != "y" && is_column_somewhere(other);
        });
        if (column != names.end()) {
            return no_single_value(i, names, *column);
        } else if (!only_variables && std::ranges::contains(names, "P")) {
            problem.message = "P is not defined. A probability is written P(X < 3)";
        } else if (names.size() > 1) {
            problem.message = listed(shown_names(names)) + " are not defined";
        } else if (work.table && (name == "x" || name == "y")) {
            problem.message =
                name + (work.calculated ? " is not a column of this table" : " has no value here");
        } else if (name == "x" && lines_[i].kind == LineKind::Function) {
            problem.message = std::format("x has no value here, because {} is a function of {}",
                                          lines_[i].name, work.parameter);
        } else if (name == "x") {
            problem.message = "x is only for curves, and for functions such as f(x) = x^2";
        } else if (name == "y") {
            problem.message = "y can only be at the start of a line, as in y = x^2";
        } else if (const std::string better = written_better(i, name); !better.empty()) {
            problem.message = shown_name(name) + " is not defined";
            const Expression* found = nullptr;
            for (const Expression* e : expressions_of(i)) {
                if (found == nullptr) found = find_variable(*e, name);
            }
            if (found != nullptr) {
                problem.from = found->from;
                problem.to = found->to;
                problem.instead = better;
            }
        } else if (const std::string function = function_of_name(i, name); !function.empty()) {
            problem = not_a_name(i, function, name);
            problem.unfinished = true;
        } else if (!only_variables) {
            problem.message = std::format("{0} is not defined. Write {0}(x) = … on another line",
                                          shown_name(name));
        } else {
            problem.message = shown_name(name) + " is not defined";
        }
        return problem;
    }

    // Calculates line `other`, which defines `name`, because line `i` needs it. Returns false if it
    // has no value, or if it needs line `i` itself. Ans has no name.
    bool need(std::size_t i, std::size_t other, std::string_view name = "") {
        calculate(other);
        return has_value(i, other, name);
    }

    // Whether line `other`, which is calculated, has what line `i` needs. If not, line `i` says so.
    bool has_value(std::size_t i, std::size_t other, std::string_view name) {
        if (lines_[i].kind == LineKind::Wrong) return false;  // they need each other
        if (lines_[other].value || lines_[other].complex || lines_[other].list ||
            work_[other].matrix || curves_[other].expression || lines_[other].distribution) {
            return true;
        }
        if (!work_[other].letters.empty() && lines_[other].problem.message.empty()) {
            if (values_.variables.contains(name)) return true;
            std::vector<std::string> numbers;
            for (const double value : work_[other].found.at(std::string(name))) {
                numbers.push_back(shown_number(value));
            }
            wrong(i, std::format("{0} can be {1}, so {0} has no single value", shown_name(name),
                                 listed(numbers, "or")));
            return false;
        }
        if (work_[other].fit && lines_[other].problem.message.empty()) {
            if (is_letter_of(other, name)) return true;
            wrong(i, std::format("There is no curve for {}", shown_name(name)));
            return false;
        }
        const bool column = work_[other].table.has_value();
        if (column && lines_[other].problem.message.empty()) return true;
        const std::string shown = shown_function(name);
        if (work_[other].random && lines_[other].kind == LineKind::Unfinished) {
            set_problem(i, {.message = std::format("The line of {} is not finished", shown),
                            .unfinished = true});
            return false;
        }
        if (lines_[other].kind == LineKind::Points) {
            const std::string_view numbers = coordinates_of(other);
            wrong(i, std::format("{0} is a point, which has no single value. {1}", shown,
                                 numbers.empty() ? "A vector is written in [ ]"
                                                 : std::format("For a vector, write {} = [{}]",
                                                               shown, numbers)));
            return false;
        }
        std::string message;
        if (lines_[other].kind == LineKind::Wrong) {
            message = column ? "There is a mistake in the column " +
                                   (shown.empty() ? "at the front" : shown)
                      : shown.empty() ? "There is a mistake in the line above"
                                      : std::format("There is a mistake in the line of {}", shown);
        } else {
            message = (!shown.empty() ? shown
                       : column       ? "The first column"
                                      : "The line above") +
                      " has no value yet";
        }
        set_problem(i, {.message = std::move(message), .unfinished = true});
        return false;
    }

    // Ans is the result of the nearest line above that calculates a number, or the solution of an
    // equation. 2^10 = 1024 has none: it is only true.
    std::optional<std::size_t> line_of_ans(std::size_t i) const {
        for (std::size_t other = i; other-- > 0;) {
            const LineKind kind = lines_[other].kind;
            const Work& work = work_[other];
            const bool only_true =
                kind == LineKind::Equation &&
                (work.is_system ? work.unknowns.empty()
                                : work.equation && lines_[other].unknown.empty());
            if (kind != LineKind::Empty && !lines_[other].has_curve() && !only_true &&
                !work.are_points && !work.fit && !work.tilde &&
                !(work.expression && is_whole_line(*work.expression))) {
                return other;
            }
        }
        return std::nullopt;
    }

    bool find_ans(std::size_t i) {
        const std::optional<std::size_t> found = line_of_ans(i);
        if (!found) {
            set_problem(i,
                        {.message = "There is no result above to go on from", .unfinished = true});
            return false;
        }
        const std::size_t other = *found;
        const Work& work = work_[other];
        calculate(other);
        const bool solved = !work.why_no_solution.empty();
        if (!work.solution && !solved && !has_value(i, other, "")) return false;
        if (lines_[i].kind == LineKind::Wrong) return false;  // they need each other
        if (solved) {
            wrong(i, work.why_no_solution);
            return false;
        }
        values_.lists.erase(std::string(kAns));
        values_.complex.erase(std::string(kAns));
        values_.matrices.erase(std::string(kAns));
        if (work.solution && work.solution->im == 0) {
            values_.ans = work.solution->re;
        } else if (work.solution) {
            values_.complex.emplace(kAns, *work.solution);
        } else if (lines_[other].list) {
            values_.lists.emplace(kAns, lines_[other].list);
        } else if (work_[other].matrix) {
            values_.matrices.emplace(kAns, work_[other].matrix);
        } else if (lines_[other].complex) {
            values_.complex.emplace(kAns, *lines_[other].complex);
        } else {
            values_.ans = *lines_[other].value;
        }
        ans_line_[i] = other;
        return true;
    }

    // What Ans is below equation `i`, whose real solutions are `numbers`. There can be others.
    void set_solution(std::size_t i, const std::vector<double>& numbers, std::size_t others = 0) {
        constexpr std::size_t kMostListed = 3;
        Work& work = work_[i];
        const std::size_t count = numbers.size() + others;
        if (count == 1 && others == 0) {
            work.solution = Complex{numbers.front(), 0};
        } else if (count == 0) {
            work.why_no_solution = "The equation above has no solution";
        } else if (others > 0 || count > kMostListed) {
            work.why_no_solution = std::format(
                "The equation above has {} solutions, so Ans has no single value", count);
        } else {
            std::vector<std::string> texts;
            for (const double number : numbers) texts.push_back(shown_number(number));
            const std::string& unknown = lines_[i].unknown;
            const bool has_range = work.from || work.to;
            work.why_no_solution =
                count == 2 && numbers[0] < 0 && numbers[1] > 0 && work.equation && !has_range
                    ? std::format("Ans can be {}. For only {}, add , {} > 0 to the equation",
                                  listed(texts, "or"), texts[1], unknown)
                    : std::format("Ans can be {}, so Ans has no single value", listed(texts, "or"));
        }
    }
    void set_solution(std::size_t i, const Solutions& solved, bool only_real) {
        using Outcome = Solutions::Outcome;
        Work& work = work_[i];
        if (solved.outcome == Outcome::Every) {
            work.why_no_solution = std::format(
                "Every {} is a solution above, so Ans has no single value", lines_[i].unknown);
        } else if (std::ranges::any_of(solved.list,
                                       [](const Solution& s) { return s.period != 0; })) {
            work.why_no_solution =
                "The equation above has more than one solution, so Ans has no single value";
        } else if (only_real && solved.list.empty() && !solved.complex.empty()) {
            work.why_no_solution = "The equation above has no real solution";
        } else {
            std::vector<double> numbers;
            for (const Solution& solution : solved.list) numbers.push_back(solution.value);
            std::size_t others = 0;
            if (!only_real) {
                for (const ComplexSolution& solution : solved.complex) others += solution.count();
            }
            if (numbers.empty() && others == 1) {
                work.solution = solved.complex.front().value;
            } else {
                set_solution(i, numbers, others);
            }
            work.solution_is_rounded = numbers.size() == 1 && solved.list.front().is_rounded;
        }
    }
    // The same for a line that finds several letters: `numbers` are what the first one can be.
    void set_solution(std::size_t i, const std::vector<std::string>& letters,
                      const std::vector<double>& numbers) {
        if (letters.size() == 1) return set_solution(i, numbers);
        std::vector<std::string> names;
        for (const std::string& letter : letters) names.push_back(shown_name(letter));
        work_[i].why_no_solution = std::format(
            "The line above gives {}, so Ans has no single value", listed(names, "and"));
    }

    // What a column is called in a message.
    std::string title_of_column(std::size_t i) const {
        return table_names_[*work_[i].table].title(work_[i].column);
    }

    // Every line from `i` on that is being calculated right now needs the next one, and the last
    // one needs line `i` again.
    void report_circle(std::size_t i) {
        const auto first = std::ranges::find(active_, i);
        std::vector<std::string> names;
        for (auto line = first; line != active_.end(); ++line) {
            const std::string& name = lines_[*line].name;
            names.push_back(!name.empty()                   ? name
                            : work_[*line].table            ? title_of_column(*line)
                            : work_[*line].starts_with_y    ? "y"
                            : work_[*line].fit              ? "a fit"
                            : !work_[*line].letters.empty() ? work_[*line].letters.front()
                                                            : "a line with Ans");
        }
        const std::string message =
            names.size() == 1
                ? names[0] + " cannot be calculated from itself"
                : listed(shown_names(names)) + " need each other, so none has a value";
        for (auto line = first; line != active_.end(); ++line) wrong(*line, message);
    }

    // The names in line `i` have their values now.
    void find_result(std::size_t i) {
        if (work_[i].random) return find_distribution(i);
        if (!work_[i].letters.empty()) return find_letters_of(i);
        if (!work_[i].system.empty()) return find_unknowns_of(i);
        if (work_[i].equation) return solve_equation(i);
        if (work_[i].are_points) return place_points(i);
        if (work_[i].fit) return find_fit(i);
        Line& line = lines_[i];
        work_[i].expression = with_products(work_[i].expression, values_);
        const Expression& expression = *work_[i].expression;
        line.decimal = uses_decimal(i);
        auto found = with_names(expression, values_);
        if (found && has_matrices(*found->expression)) {
            const auto calculated =
                without_matrices(found->expression, values_, angle_mode_, integrals());
            if (!calculated) return set_problem(i, calculated.error());
            if (calculated->matrix) return find_matrix(i, *calculated);
            found = measured(calculated->expression);
        }
        if (found && has_lists(*found->expression)) {
            if (is_whole_line(expression)) return describe_list(i, *found->expression);
            const auto calculated =
                without_lists(found->expression, values_, angle_mode_, integrals());
            if (!calculated) return set_problem(i, calculated.error());
            if (!calculated->expression) return find_list(i, *calculated);
            found = measured(calculated->expression);
        }
        if (!found) return set_problem(i, found.error());
        Prepared prepared = std::move(*found);
        if (expression.kind == Kind::Integral) {
            integrands_[i] = measure(prepared.expression->parts[0]);
            line.integral = LineIntegral{.variable = expression.name};
        }
        const auto computed = with_integrals(prepared.expression, line.integral);
        if (line.integral && std::isnan(line.integral->to)) {  // an end has no value
            line.integral.reset();
            integrands_[i] = {};
        }
        if (line.integral) {
            describe_integral(i);
            line.wave = is_wave(*integrands_[i].expression);
        }
        if (!computed) return set_problem(i, computed.error());
        prepared = measure(*computed);
        if (line.has_curve()) {
            line.problem = why_never_a_value(prepared, angle_mode_).value_or(Problem{});
            if (line.kind == LineKind::Function) values_.functions[line.name] = prepared;
            if (work_[i].starts_with_y) values_.functions[curve_of_y(i)] = prepared;
            line.curve_name = curve_name_of(i);
            line.wave = is_wave(*prepared.expression);
            if (line.problem.message.empty() && is_never_real(prepared, angle_mode_)) {
                line.note =
                    LineNote{.message = "Its values are not real numbers, so there is no curve"};
            }
            curves_[i] = std::move(prepared);
            show_derivative(i);
            return;
        }
        auto value = evaluate(prepared, angle_mode_);
        if (!value) {
            const auto any = evaluate_complex(prepared, angle_mode_);
            if (!any) return set_problem(i, any.error());
            if (!any->value.is_real()) return show_complex(i, *any, prepared.complex);
            // sqrt(-4)^2 is -4, but only because √-4 has a value.
            value = any->value.re;
            line.note =
                LineNote{.message = "Calculated with complex numbers, because " + any->because};
        }
        line.value = *value;
        work_[i].angle = angle_of(expression, i);
        describe_probability(i, expression, values_, 0);
        if (line.kind == LineKind::Variable) {
            values_.variables[line.name] = *value;
            line.adjustable =
                is_plain_number(expression) &&
                !std::ranges::contains(work_[i].tokens, TokenKind::Degree, &Token::kind);
            line.constant = stands_alone(uses_of(expression));
        }
        if (line.adjustable) return;
        const Formula typed = formula_of(expression);
        ShownValue shown = shown_value(*value, line.decimal, &typed);
        if (work_[i].angle == Angle::Inverse && *value != 0) add_degrees(shown, *value);
        line.result = std::move(shown.formula);
        line.result_text = std::move(shown.text);
        line.copies = std::move(shown.copies);
    }

    // A number that no other line has a part in, and that needs no integral
    static bool stands_alone(const Uses& uses) {
        return uses.variables.empty() && uses.functions.empty() && !uses.ans && !uses.integral;
    }

    // The value of line `i` is not a real number. Whether that was to be expected, because there is
    // an i in the line, or a w that is 3 + 4i.
    void show_complex(std::size_t i, const ComplexValue& found, bool expected) {
        Line& line = lines_[i];
        const Complex& value = found.value;
        line.complex = value;
        if (line.kind == LineKind::Variable) {
            values_.complex[line.name] = value;
            line.points = {{value.re, value.im}};
            line.constant = stands_alone(uses_of(*work_[i].expression));
        }
        const Formula typed = formula_of(*work_[i].expression);
        auto shown = shown_complex({.value = value}, line.decimal, &typed);
        // 5 has the result 5, but a = 5 has none.
        if (!shown && line.kind == LineKind::Number) {
            shown = shown_complex({.value = value}, line.decimal);
        }
        if (shown) {
            line.result = std::move(shown->formula);
            line.result_text = std::move(shown->text);
            line.copies = std::move(shown->copies);
        }
        if (expected) {
            line.polar = shown_polar(value, line.decimal, &typed);
        } else {
            line.note = LineNote{.message = "Not a real number, because " + found.because};
        }
    }

    // ---- Results that are lists (step 23) ----

    // L = 2v + 1
    void find_list(std::size_t i, const WithoutLists& found) {
        Line& line = lines_[i];
        const Expression& expression = *work_[i].expression;
        if (line.has_curve() || !found.list) {
            return wrong(i, "A list of curves cannot be drawn yet");
        }
        std::vector<double> numbers = found.list->numbers;
        std::erase_if(numbers, [](double number) { return std::isnan(number); });
        if (numbers.empty()) {
            return wrong(i, (found.name.empty() ? "This list" : found.name) + " has no numbers");
        }
        line.kind = LineKind::List;
        line.list = found.list;
        if (!line.name.empty()) values_.lists[line.name] = found.list;
        const bool says_all = expression.kind == Kind::List &&
                              std::ranges::all_of(expression.parts, [](const ExpressionPtr& part) {
                                  return is_plain_number(*part);
                              });
        if (says_all) return;
        ShownList shown = shown_list(numbers, line.decimal, formula_of(expression));
        show_rows(i, std::move(shown.rows));
        for (const ShownValue& shown_row : line.rows) {
            line.copies.insert(line.copies.end(), shown_row.copies.begin(), shown_row.copies.end());
        }
        if (shown.cut) line.note = LineNote{.message = std::format("{} numbers", numbers.size())};
        offer_curve(i);
    }

    // ---- Results that are matrices (step 23) ----

    // A = [2, 1; 1, -1], or A^-1
    void find_matrix(std::size_t i, const WithoutMatrices& found) {
        Line& line = lines_[i];
        const Expression& expression = *work_[i].expression;
        if (line.has_curve()) {
            return wrong(
                i, (found.name.empty() ? "This" : found.name) + " is a matrix, so it has no curve");
        }
        line.kind = LineKind::Matrix;
        work_[i].matrix = found.matrix;
        if (!line.name.empty()) values_.matrices[line.name] = found.matrix;
        const auto says_all = [](const auto& self, const Expression& e) -> bool {
            return e.kind == Kind::List ? std::ranges::all_of(e.parts,
                                                              [&self](const ExpressionPtr& part) {
                                                                  return self(self, *part);
                                                              })
                                        : is_plain_number(e);
        };
        if (says_all(says_all, expression)) return;
        std::vector<double> numbers;
        std::vector<std::optional<ExactNumber>> known;
        for (const Quantity& number : found.matrix->numbers) {
            numbers.push_back(number.value());
            known.push_back(number.is_exact() ? number.shown_fraction()
                                              : find_exact(number.value()));
        }
        ShownMatrix shown = shown_matrix(numbers, known, found.matrix->columns, line.decimal,
                                         formula_of(expression));
        line.result = std::move(shown.value.formula);
        line.result_text = std::move(shown.value.text);
        line.copies = std::move(shown.value.copies);
        if (shown.cut) {
            line.note = LineNote{.message = std::format("{} rows and {} columns",
                                                        found.matrix->rows, found.matrix->columns)};
        }
    }

    // 4.9t^2, where t is the first column of a table, can also be meant as a curve.
    void offer_curve(std::size_t i) {
        const Expression& expression = *work_[i].expression;
        const std::vector<ColumnCode> columns = uses_of(expression).columns;
        if (columns.size() != 1 || columns[0].column != 0 || has_function_of_list(expression)) {
            return;
        }
        const std::string t = table_names_[columns[0].table].title(0);
        const std::string written = as_curve(i, t);
        if (written.empty()) return;
        LineNote& note = lines_[i].note ? *lines_[i].note : lines_[i].note.emplace();
        note.message = std::format(
            "{} numbers, one for each {}",
            std::ranges::count_if(lines_[i].list->numbers, [](double x) { return !std::isnan(x); }),
            t);
        note.button = "Draw a Curve";
        note.written = written;
    }
    static bool has_function_of_list(const Expression& e) {
        if (e.kind == Kind::Index || (e.kind == Kind::Special && takes_list(e.special->id))) {
            return true;
        }
        return std::ranges::any_of(
            e.parts, [](const ExpressionPtr& part) { return has_function_of_list(*part); });
    }

    // stats(v), histogram(v, 5) or boxplot(v)
    void describe_list(std::size_t i, const Expression& prepared) {
        Line& line = lines_[i];
        if (!line.name.empty()) {
            return wrong(i, std::format("{}( ) shows many numbers, so it cannot have a name",
                                        prepared.special->name));
        }
        const auto data = data_of(prepared, values_, angle_mode_, integrals());
        if (!data) return set_problem(i, data.error());
        switch (prepared.special->id) {
            case SpecialId::Statistics: {
                auto found = statistics_of(*data);
                if (!found) return wrong(i, found.error());
                line.kind = LineKind::Statistics;
                line.statistics = std::move(*found);
                line.statistics->of_list = std::ranges::any_of(
                    prepared.parts,
                    [this](const ExpressionPtr& part) { return is_list(*part, &values_); });
                for (const Statistic& row : line.statistics->rows) {
                    if (!line.result_text.empty()) line.result_text += "; ";
                    const std::string& name = row.label.empty() ? row.sign : row.label;
                    line.result_text += std::format("{} = {}", name, row.text);
                }
                return;
            }
            case SpecialId::Histogram: {
                auto found = histogram_of(*data);
                if (!found) return wrong_histogram(i, *data, found.error());
                line.kind = LineKind::Histogram;
                line.histogram = std::move(*found);
                line.histogram->label = label_of_list(i);
                line.histogram->variable = number_of_list(i, *data);
                return;
            }
            default: {
                auto found = box_plot_of(*data);
                if (!found) return wrong(i, found.error());
                line.kind = LineKind::BoxPlot;
                line.box_plot = std::move(*found);
                line.box_plot->label = label_of_list(i);
                return;
            }
        }
    }

    // The v of histogram(v, 5), as it is typed; nothing for [3, 5, 8].
    std::optional<Formula> label_of_list(std::size_t i) const {
        for (const ExpressionPtr& part : work_[i].expression->parts) {
            if (!is_list(*part, &values_)) continue;
            return part->kind == Kind::List ? std::nullopt : std::optional(formula_of(*part));
        }
        return std::nullopt;
    }

    // One of its numbers, for 5 ≤ v < 10: v, or 2v as it is typed. x if that is long, and for
    // [3, 5, 8].
    std::string number_of_list(std::size_t i, const ListData& data) const {
        constexpr std::size_t kMost = 16;  // characters
        for (const ExpressionPtr& part : work_[i].expression->parts) {
            if (!is_list(*part, &values_)) continue;
            if (part->kind == Kind::NamedList) return data.name;
            if (part->kind == Kind::List || part->to > part->from + kMost) break;
            return lines_[i].text.substr(part->from, part->to - part->from);
        }
        return "x";
    }

    // The 5 of histogram(v, 5), or null.
    const Expression* width_of_bars(const Expression& histogram) const {
        for (const ExpressionPtr& part : histogram.parts) {
            if (!is_list(*part, &values_)) return part.get();
        }
        return nullptr;
    }

    // Says what is wrong with a histogram, and offers a good width if it is that.
    void wrong_histogram(std::size_t i, const ListData& data, std::string message) {
        Problem problem{.message = std::move(message)};
        const Expression* const width = width_of_bars(*work_[i].expression);
        if (data.width && width != nullptr && !data.numbers.empty()) {
            problem.from = width->from;
            problem.to = width->to;
            problem.instead =
                expr::format_for_display(stats::good_width(data.numbers, data.counts));
        }
        set_problem(i, std::move(problem));
    }

    // ---- Random variables (step 23) ----

    // X ~ N(100, 15), whose names have their values now.
    void find_distribution(std::size_t i) {
        Line& line = lines_[i];
        const RandomLine& random = *work_[i].random;
        const stats::DistributionKind kind = random.distribution->kind;
        line.decimal = uses_decimal(i) || has_only_decimals(kind);
        std::array<double, 2> values{0, 1};
        for (std::size_t k = 0; k < work_[i].numbers.size(); ++k) {
            const auto value = number_of(*work_[i].numbers[k]);
            if (!value) return set_problem(i, value.error());
            values[k] = *value;
        }
        const auto made = stats::make_distribution(kind, values[0], values[1]);
        if (!made) {
            const std::vector<Token>& tokens = random.numbers[made.error()];
            const bool plain = is_plain_number(*work_[i].numbers[made.error()]);
            return wrong(i,
                         std::string(why_no_distribution(kind, made.error())) +
                             (plain ? "" : ", but it is " + shown_number(values[made.error()])),
                         tokens.front().from, tokens[tokens.size() - 2].to);
        }
        line.distribution = *made;
        RandomVariable x = random_variable(*made);
        if (line.has_curve()) {
            Expression density{.kind = Kind::Special, .special = &density_function(kind)};
            density.parts.push_back(std::make_shared<const Expression>(
                Expression{.kind = Kind::Parameter, .name = "x"}));
            for (const Prepared& number : x.numbers) density.parts.push_back(number.expression);
            curves_[i] = measure(std::make_shared<const Expression>(std::move(density)));
        }
        values_.randoms.insert_or_assign(line.name, std::move(x));
        line.note = LineNote{.message = described(*made)};
        if (kind == stats::DistributionKind::Normal && made->second != 1) add_variance_button(i);
    }

    // Textbooks write N(μ, σ) or N(μ, σ²), and N(100, 225) does not say which one it is. N(100,
    // 15^2) and N(100, √225) do.
    void add_variance_button(std::size_t i) {
        const std::vector<Token>& second = work_[i].random->numbers[1];
        if (second.size() != 2 || second[0].kind != TokenKind::Number) return;
        const std::size_t from = second[0].from;
        const std::size_t to = second[0].to;
        const std::string typed = lines_[i].text.substr(from, to - from);
        LineNote& note = *lines_[i].note;
        note.button = typed + " Is the Variance";
        note.written = lines_[i].text;
        note.written.replace(from, to - from, "sqrt(" + typed + ")");
    }

    // What the graph shades for a line that is only P(85 < X < 115) or 1 - P(X = 0). `letter` is
    // the value of the parameter, for a condition such as P(X < a) = 0.95.
    void describe_probability(std::size_t i, const Expression& e, const Values& values,
                              double letter) {
        const bool rest =
            e.kind == Kind::Subtract && e.parts[0]->kind == Kind::Number && e.parts[0]->value == 1;
        const Expression& p = rest ? *e.parts[1] : e;
        if (p.kind != Kind::Special || !is_probability(p)) return;
        const auto prepared = ready(p, values);
        if (!prepared) return;
        const Expression& filled_in = *prepared->expression;
        std::vector<double> numbers;
        for (const ExpressionPtr& part : filled_in.parts) {
            const auto value = evaluate(measure(part), angle_mode_, letter);
            if (!value) return;
            numbers.push_back(*value);
        }
        const auto distribution = distribution_of(filled_in, numbers);
        if (!distribution) return;
        LineProbability shown{.distribution = *distribution, .variable = p.name, .outside = rest};
        shown.exactly = p.special->id == SpecialId::Exactly;
        const auto line = defined_in_.find(p.name);
        if (line != defined_in_.end()) shown.line = line->second;
        shown.range = {.from = numbers[0], .to = shown.exactly ? numbers[0] : numbers[1]};
        if (!shown.exactly) {
            shown.range.with_from = p.with_from;
            shown.range.with_to = p.with_to;
        }
        const std::vector<Token> tokens = tokenize(lines_[i].text).tokens;
        const EndPlaces places = end_places(tokens, names_);
        const auto can_be_dragged = [](const Expression& end) {
            const Uses uses = uses_of(end);
            return !uses.parameter && uses.variables.empty() && uses.functions.empty() && !uses.ans;
        };
        shown.from_start = places.from.from;
        shown.from_end = places.from.to;
        shown.from_draggable = places.from.to > 0 && can_be_dragged(*p.parts.front());
        shown.to_start = places.to.from;
        shown.to_end = places.to.to;
        shown.to_draggable = places.to.to > 0 && can_be_dragged(*p.parts[own_parts(p) - 1]);
        if (shown.exactly && !stats::is_discrete(distribution->kind)) {
            lines_[i].note = LineNote{
                .message = std::format("{} can be any number, so each single one has probability 0",
                                       shown_name(p.name))};
        }
        lines_[i].probability = std::move(shown);
    }

    // P(X < a) = 0.95, whose other names have their values now: finds a.
    void find_letters_of(std::size_t i) {
        Line& line = lines_[i];
        Work& work = work_[i];
        line.decimal = true;
        Interval range;
        for (const bool start : {true, false}) {
            const std::optional<End>& end = start ? work.from : work.to;
            if (!end) continue;
            const auto value = number_of(*end->expression);
            if (!value) return set_problem(i, value.error());
            (start ? range.from : range.to) = *value;
            (start ? range.from_included : range.to_included) = end->included;
        }
        Values values = values_;  // and the letters that are found here
        std::vector<ShownValue> rows;
        std::vector<OneSided> sides;  // of two conditions for two letters
        for (std::size_t k = 0; k < work.conditions.size(); ++k) {
            const WrittenEquation& condition = work.conditions[k];
            std::expected<Condition, Problem> prepared = prepared_condition(condition, values);
            if (!prepared) return set_problem(i, prepared.error());
            if (condition.letter.empty()) {
                const auto side = one_sided(*prepared, angle_mode_);
                if (!side)
                    return wrong(i,
                                 "Two letters can only be found from conditions such as "
                                 "P(X < 5) = 0.1, P(X > 9) = 0.3");
                sides.push_back(*side);
                continue;
            }
            const FoundLetter found =
                find_letter(*prepared, angle_mode_, range, shown_name(condition.letter));
            if (!found.problem.empty()) return wrong(i, found.problem);
            std::vector<double>& all = work.found[condition.letter];
            for (const double value : found.neighbors) {
                rows.push_back(neighbor_row(condition, *prepared, value));
                all.push_back(value);
            }
            for (const double value : found.values) {
                rows.push_back(letter_row(condition.letter, value));
                all.push_back(value);
            }
            if (found.values.size() == 1 && found.neighbors.empty()) {
                values.variables[condition.letter] = found.values.front();
            } else if (k + 1 < work.conditions.size()) {
                return wrong(i, std::format("{} has no single value for the next condition",
                                            shown_name(condition.letter)));
            }
            if (k > 0 || found.values.size() + found.neighbors.size() == 0) continue;
            describe_probability(
                i, *condition.left, with_randoms(condition, values),
                found.values.empty() ? found.neighbors.back() : found.values.front());
        }
        if (!sides.empty()) {
            const std::string why = find_two_letters(i, sides, values, rows);
            if (!why.empty()) return wrong(i, why);
            WrittenEquation first = work.conditions.front();
            first.letter = work.letters.front();  // the numbers of X have their values now
            describe_probability(i, *first.left, with_randoms(first, values), 0);
        }
        for (const std::string& letter : work.letters) {
            const auto found = values.variables.find(letter);
            if (letter != "x" && found != values.variables.end()) {
                values_.variables[letter] = found->second;
            }
        }
        set_solution(i, work.letters, work.found[work.letters.front()]);
        show_rows(i, std::move(rows));
    }

    // The values, with the numbers of X where the letter of the condition is in them.
    Values with_randoms(const WrittenEquation& condition, const Values& values) const {
        Values all = values;
        for (const auto& [name, numbers] : condition.randoms) {
            RandomVariable x{.kind = work_[defined_in_.at(name)].random->distribution->kind};
            for (const ExpressionPtr& number : numbers) {
                // The two letters of N(m, s) have no values yet, and one_sided() asks for none.
                const bool open = condition.letter.empty();
                x.numbers.push_back(
                    open ? measure(std::make_shared<const Expression>(Expression{.value = 1}))
                         : prepare(*number, values));
            }
            all.randoms.insert_or_assign(name, std::move(x));
        }
        return all;
    }

    std::expected<Condition, Problem> prepared_condition(const WrittenEquation& written,
                                                         const Values& values) const {
        const Values all = with_randoms(written, values);
        Condition condition;
        for (const bool left : {true, false}) {
            const Expression& side = left ? *written.left : *written.right;
            auto prepared = ready(side, all);
            if (!prepared) return std::unexpected(prepared.error());
            (left ? condition.left : condition.right) = std::move(*prepared);
        }
        return condition;
    }

    // The two letters of X ~ N(m, s) or U(a, b), from two conditions. Returns what is wrong, if
    // they cannot be found.
    std::string find_two_letters(std::size_t i, const std::vector<OneSided>& sides, Values& values,
                                 std::vector<ShownValue>& rows) const {
        const Work& work = work_[i];
        const std::string only_these =
            std::format("{} can only be found together as the numbers of X ~ N(m, s) or U(a, b)",
                        listed(shown_names(work.letters)));
        const std::string& name = work.conditions[0].randoms.begin()->first;
        const bool same_x = sides.size() == 2 && work.conditions[0].randoms.size() == 1 &&
                            work.conditions[1].randoms.contains(name);
        if (!same_x) return only_these;
        const Work& x = work_[defined_in_.at(name)];
        const stats::DistributionKind kind = x.random->distribution->kind;
        if (kind != stats::DistributionKind::Normal && kind != stats::DistributionKind::Uniform) {
            return only_these;
        }
        std::array<std::string, 2> letters;
        std::array<bool, 2> squared{};
        for (const std::size_t k : {0U, 1U}) {
            const Expression* number = x.numbers[k].get();
            if (number->kind == Kind::Builtin) {  // |s| for N(m, s^2), and N(m, √v)
                squared[k] = number->builtin->id == expr::Builtin::Sqrt;
                number = number->parts[0].get();
            }
            if (number->kind != Kind::Variable || !is_letter_of(i, number->name)) {
                return only_these;
            }
            letters[k] = number->name;
        }
        const auto found = two_numbers(kind, sides[0], sides[1]);
        if (!found) return std::format("No {} give this", listed(shown_names(work.letters)));
        for (const std::size_t k : {0U, 1U}) {
            const double value = k == 0 ? found->first : found->second;
            values.variables[letters[k]] = squared[k] ? value * value : value;
            rows.push_back(letter_row(letters[k], values.variables[letters[k]]));
        }
        return "";
    }

    // "P(X ≤ 3) = 0.7758750916" for a k that almost gives what is wanted, or "n = 10: P(X ≥ 1) =
    // 0.9436864853".
    ShownValue neighbor_row(const WrittenEquation& written, const Condition& condition,
                            double value) const {
        const bool left = uses_of(*condition.left.expression).parameter;
        const ExpressionPtr& side = left ? written.left : written.right;
        const double result =
            evaluate(left ? condition.left : condition.right, angle_mode_, value).value_or(0);
        const ShownValue number = shown_value(result, true);
        const ExpressionPtr filled_in = with_value(side, value);
        std::vector<Formula> parts;
        std::string text;
        if (filled_in == side) {  // the letter is in the numbers of X
            const ShownValue letter = letter_row(written.letter, value);
            parts = {letter.formula, {.kind = FormulaKind::Text, .text = ":  "}};
            text = letter.text + ": ";
        }
        parts.push_back(formula_of(*filled_in));
        parts.push_back(sign("="));
        parts.push_back(number.formula);
        text += input_text(*filled_in) + " = " + number.text;
        return {row(std::move(parts)), std::move(text), number.copies};
    }

    // ---- Results of fits (step 22) ----

    // The columns that line `i` fits its formula to have their values now.
    void find_fit(std::size_t i) {
        Line& line = lines_[i];
        const FitLine& fit = *work_[i].fit;
        const TableMaker& maker = tables_[fit.table].maker;
        const std::vector<Column>& columns = maker.table().columns();
        line.decimal = true;
        ColumnPlaces places = maker.places();
        for (std::size_t k = 0; k < fit.letters.size(); ++k) {
            places.emplace(fit.letters[k], columns.size() + k);
        }
        const auto left = ready(*fit.left, places);
        const auto right = ready(*fit.right, places);
        if (!left || !right) return set_problem(i, !left ? left.error() : right.error());
        for (const Prepared* const side : {&*left, &*right}) {
            if (const auto problem = why_never_a_value(*side, angle_mode_)) {
                return set_problem(i, *problem);
            }
        }
        FitQuestion question{.left = *left,
                             .right = *right,
                             .columns = std::vector<std::span<const double>>(columns.size()),
                             .nameless = fit.nameless,
                             .letters = fit.letters,
                             .angle_mode = angle_mode_,
                             .itself = std::ranges::contains(fitted_itself_, i)};
        for (std::size_t c = 0; c < columns.size(); ++c) {
            question.titles.push_back(table_names_[fit.table].title(c));
        }
        for (const std::size_t c : columns_used(uses_of_line(i), maker.places())) {
            question.columns[c] = maker.table().values(c);
        }
        const FitAnswer answer = find_letters(question);

        LineFit& shown = line.fit.emplace(LineFit{.table = fit.table, .points = answer.points});
        shown.column = fit.target;
        shown.of_ln = answer.of_ln;
        shown.has_choice = answer.has_choice;
        const ExpressionPtr y = with_formulas(fit.left, fit.nameless);
        shown.y = formula_of(*y);
        if (answer.has_choice) {
            shown.ln_y = formula_of(Expression{
                .kind = Kind::Builtin, .builtin = expr::find_builtin("ln"), .parts = {y}});
        }
        shown.unsuitable = answer.unsuitable;
        if (!answer.problem.message.empty()) {
            const std::vector<double> any(places.size(), 0.7319);  // for each column and letter
            for (const Prepared* const side : {&*left, &*right}) {
                if (is_never_real(*side, angle_mode_, any)) {
                    return set_problem(i, not_real_in_fit(*side->expression));
                }
            }
            return set_problem(i, answer.problem);
        }
        if (!std::isnan(answer.unexplained)) {
            shown.r_squared = 1 - answer.unexplained;
            shown.r_squared_text = part_of_one(shown.r_squared, answer.unexplained);
        }
        if (answer.r) {
            const double less = answer.unexplained / (1 + std::fabs(*answer.r));
            shown.r_text = part_of_one(*answer.r, less);
        }
        std::vector<ShownValue> rows;
        for (std::size_t k = 0; k < fit.letters.size(); ++k) {
            values_.variables[fit.letters[k]] = answer.letters[k];
            rows.push_back(letter_row(fit.letters[k], answer.letters[k]));
        }
        show_rows(i, std::move(rows));
        find_curve_of_fit(i);
        write_fit(i);
        add_notes(i, answer.notes);
    }

    // The first part of a side that is not a real number: i, or a w that is 3 + 4i.
    static const Expression* complex_part(const Expression& e) {
        if (e.kind == Kind::Complex) return &e;
        for (const ExpressionPtr& part : e.parts) {
            if (const Expression* const found = complex_part(*part)) return found;
        }
        return nullptr;
    }
    static Problem not_real_in_fit(const Expression& side) {
        const Expression& part = *complex_part(side);
        Problem problem{
            .message = part.name == kImaginaryUnit
                           ? "i is the imaginary unit, so it cannot be a number to look "
                             "for. Use another letter"
                           : "A fit needs real numbers, but this is not one",
            .from = part.from,
            .to = part.to};
        if (part.name != kImaginaryUnit && !part.name.empty()) {
            problem.message =
                std::format("A fit needs real numbers, but {} is not one", shown_name(part.name));
        }
        return problem;
    }

    static std::vector<std::size_t> columns_used(const Uses& uses, const ColumnPlaces& places) {
        std::vector<std::size_t> used;
        if (uses.parameter) used.push_back(0);
        for (const std::string& name : uses.variables) {
            const auto column = places.find(name);
            if (column != places.end()) used.push_back(column->second);
        }
        return used;
    }

    // "u = 0.3070909091"
    static ShownValue letter_row(const std::string& letter, double value) {
        return with_name(letter, shown_value(value, true));
    }

    // Whether the names in the formula of a column have values, besides the other columns. The
    // curve of T = a u has the k of a first column p = k/u in it.
    bool have_values(std::size_t i, const Expression& formula) {
        Uses uses = uses_of(formula);
        uses.parameter = false;
        std::erase_if(uses.variables, [columns = columns_of(i)](const std::string& name) {
            return columns->contains(name);
        });
        Line kept = lines_[i];
        const bool found = are_defined(i, uses) && are_calculated(i, uses);
        lines_[i] = std::move(kept);  // says nothing about them
        return found;
    }

    // The curve of a fit whose letters have their values.
    void find_curve_of_fit(std::size_t i) {
        Line& line = lines_[i];
        Work& work = work_[i];
        const FitLine& fit = *work.fit;
        const TableMaker& maker = tables_[fit.table].maker;
        std::vector<ExpressionPtr> formulas(maker.table().columns().size());
        for (std::size_t c = 0; c < formulas.size(); ++c) {
            const Work& column = work_[line_of_column(i, c)];
            // Those of the fit have values already, but not always the first one.
            if (column.calculated && column.expression &&
                (c > 0 || have_values(i, *column.expression))) {
                formulas[c] = column.expression;
            }
        }
        const FitCurve curve =
            curve_of_fit(fit, table_names_[fit.table], formulas,
                         [&](const ExpressionPtr& e) { return range_at_points(*e, maker); });
        work.expression = curve.expression ? curve.expression : fit.right;
        if (!curve.expression) return line.fit->notes.push_back(curve.problem);
        const auto prepared = ready(*curve.expression);
        if (!prepared || why_never_a_value(*prepared, angle_mode_)) return;
        line.kind = line.name.empty() ? LineKind::Curve : LineKind::Function;
        if (!line.name.empty()) values_.functions[line.name] = *prepared;
        if (work.starts_with_y) values_.functions[curve_of_y(i)] = *prepared;
        line.curve_name = line.name;
        line.wave = is_wave(*prepared->expression);
        curves_[i] = *prepared;
    }

    // The lowest and the highest value of an expression with the columns of a table. NaN if it has
    // none.
    Range range_at_points(const Expression& e, const TableMaker& maker) const {
        constexpr double kNone = std::numeric_limits<double>::quiet_NaN();
        Range range{kNone, kNone};
        const auto prepared = ready(e, maker.places());
        if (!prepared) return range;
        const std::vector<std::size_t> used = columns_used(uses_of(e), maker.places());
        std::vector<double> numbers(maker.table().columns().size(), kNone);
        for (std::size_t row = 0; row < maker.table().rows(); ++row) {
            for (const std::size_t c : used) numbers[c] = maker.table().values(c)[row];
            if (std::ranges::any_of(used, [&](std::size_t c) { return std::isnan(numbers[c]); })) {
                continue;
            }
            const auto value = evaluate(*prepared, angle_mode_, numbers[0], numbers);
            if (!value) continue;
            range.low = std::fmin(range.low, *value);
            range.high = std::fmax(range.high, *value);
        }
        return range;
    }

    // Whether two expressions have the same values at the points, as far as anyone could see.
    bool same_at_points(const Expression& a, const Expression& b, const TableMaker& maker) const {
        constexpr double kSame = 1e-7;  // as a part of how much they change from point to point
        const Range values = range_at_points(a, maker);
        const Range apart =
            range_at_points(Expression{.kind = Kind::Subtract,
                                       .parts = {std::make_shared<const Expression>(a),
                                                 std::make_shared<const Expression>(b)}},
                            maker);
        const double change = values.high - values.low;
        const double size = change > 0 ? change : std::fabs(values.high);
        return !(std::max(-apart.low, apart.high) > kSame * size);
    }

    // The formula of a fit with its numbers, and the heading for its residuals.
    void write_fit(std::size_t i) {
        const Work& work = work_[i];
        const FitLine& fit = *work.fit;
        LineFit& shown = *lines_[i].fit;
        const TableMaker& maker = tables_[fit.table].maker;
        const auto value_of = [this](const Expression& e) -> std::optional<double> {
            const auto prepared = ready(e);
            return prepared ? evaluate(*prepared, angle_mode_) : std::nullopt;
        };
        const auto numbers = [&](const ExpressionPtr& e, int digits) {
            return with_numbers(e, value_of, maker.places(), digits);
        };
        // Where t is a year, the parts of a t^2 + b t + c are large and cancel: then the copy needs
        // more digits than the numbers show.
        int digits = kShownDigits;
        for (const int more : {12, 14, 17}) {
            if (same_at_points(*fit.right, *numbers(fit.right, digits), maker)) break;
            digits = more;
        }
        const ExpressionPtr left = with_formulas(numbers(fit.left, digits), fit.nameless);
        const ExpressionPtr right = with_formulas(numbers(fit.right, digits), fit.nameless);
        const std::string own = input_text(*left);
        shown.copied = std::format("{}{} = {}", own, fit.called ? "(" + fit.parameter + ")" : "",
                                   input_text(*right));
        shown.label =
            row({left_formula(fit), sign("="),
                 formula_of(*with_formulas(numbers(fit.right, kLabelDigits), fit.nameless))});

        const bool is_curve = fit.left_column && fit.left_column == fit.target &&
                              lines_[i].has_curve() && fit.left->kind == Kind::Variable;
        const bool only_y = work.starts_with_y && y_lines_.size() == 1 && y_lines_[0] == i;
        if (is_curve && (only_y || !lines_[i].name.empty())) {
            const TableNames::Column& axis = table_names_[fit.table].columns[0];
            shown.residuals = std::format("{0} - {0}({1})", own,
                                          is_nameless_column(axis.name) ? axis.formula : axis.name);
            return;
        }
        const bool twice = std::ranges::any_of(fit.letters, [this](const std::string& letter) {
            return defined_twice_.contains(letter);
        });
        const auto typed = [&](const ExpressionPtr& e) { return with_formulas(e, fit.nameless); };
        shown.residuals = input_text(Expression{
            .kind = Kind::Subtract,
            .parts = {twice ? left : typed(fit.left), twice ? right : typed(fit.right)}});
    }

    void add_notes(std::size_t i, const std::vector<std::string>& more) {
        const FitLine& fit = *work_[i].fit;
        std::vector<std::string>& notes = lines_[i].fit->notes;
        std::vector<std::string> known;
        for (const std::string& name : uses_of(*fit.right).variables) {
            if (is_letter_of(i, name) || columns_of(i)->contains(name)) continue;
            const auto real = values_.variables.find(name);
            const auto complex = values_.complex.find(name);
            if (real == values_.variables.end() && complex == values_.complex.end()) {
                continue;  // a list or a matrix, as the L of mean(L)
            }
            known.push_back(std::format("{} = {}", shown_name(name),
                                        real != values_.variables.end()
                                            ? shown_number(real->second)
                                            : shown_number(complex->second)));
        }
        std::vector<std::string> all;
        if (!fit.letters.empty() && known.size() == 1) {
            const std::size_t equals = known[0].find(" = ");
            all.push_back(known[0].substr(0, equals) + " stays " + known[0].substr(equals + 3));
        } else if (!fit.letters.empty() && !known.empty()) {
            all.push_back(listed(known) + " stay as they are");
        }
        if (has_lonely_e(*fit.right)) {
            all.push_back("e is 2.718… here. For a number to find, use another letter");
        }
        all.insert(all.end(), more.begin(), more.end());
        notes.insert(notes.begin(), all.begin(), all.end());
    }

    // ---- Points (step 22) ----

    // While (1, 2), (3, is typed, the graph keeps the points that are finished.
    void place_first_points(std::size_t i) {
        Line line = lines_[i];
        if (fill_in(i)) place_points(i);
        line.points = std::move(lines_[i].points);
        line.constant = lines_[i].constant;
        lines_[i] = std::move(line);
    }

    void place_points(std::size_t i) {
        constexpr std::size_t kMostShown = 8;
        Line& line = lines_[i];
        line.decimal = uses_decimal(i);
        std::vector<Point> points;
        std::vector<ShownValue> shown;
        bool says_all = true;
        for (const auto& [x, y] : work_[i].coordinates) {
            std::array<double, 2> values{};
            for (const std::size_t k : {0U, 1U}) {
                const auto value = number_of(k == 0 ? *x : *y);
                if (!value) return set_problem(i, value.error());
                values[k] = *value;
            }
            points.push_back({values[0], values[1]});
            const Formula typed_x = formula_of(*x);
            const Formula typed_y = formula_of(*y);
            std::optional<ShownValue> point;
            if (!is_plain_number(*x) || !is_plain_number(*y)) {
                point = shown_point(values[0], values[1], line.decimal, typed_x, typed_y);
            }
            says_all = says_all && !point;
            if (!point) {
                const std::string text =
                    std::format("({}, {})", expr::format_for_display(values[0]),
                                expr::format_for_display(values[1]));
                point = ShownValue{
                    parentheses(
                        row({typed_x, {.kind = FormulaKind::Number, .text = ", "}, typed_y})),
                    text,
                    {text}};
            }
            shown.push_back(std::move(*point));
        }
        line.points = std::move(points);
        const Uses uses = uses_of_line(i);
        line.constant = uses.variables.empty() && uses.functions.empty();
        // A long list would only push the other lines away.
        if (!says_all && shown.size() <= kMostShown) show_rows(i, std::move(shown));
        if (work_[i].like_a_call) add_choice_button(i);
    }

    // C(10, 3) and P(10, 3) are points, but in some textbooks 10 nCr 3 and 10 nPr 3 (step 23).
    void add_choice_button(std::size_t i) {
        Line& line = lines_[i];
        const auto [n, k] = line.points.front();
        const bool counts = n >= 0 && k >= 0 && k <= n && std::round(n) == n && std::round(k) == k;
        if (!counts || (line.name != "C" && line.name != "P")) return;
        const std::string function = line.name == "C" ? "nCr" : "nPr";
        if (defined_in_.contains(function)) return;  // it means something else here
        const std::string written = function + std::string(trimmed_cell(line.text).substr(1));
        line.note = LineNote{.message = line.name + " is the name of a point here",
                             .button = "Write " + written,
                             .written = written};
    }

    // ---- Tables (step 22) ----

    // Calculates a column, or reads what is typed in it.
    void calculate_column(std::size_t i) {
        const Work& work = work_[i];
        const std::vector<Column>& columns = tables_[*work.table].maker.columns();
        // The steps say how many rows there are.
        if (work.column > 0 && columns[0].kind == ColumnKind::Steps) calculate(i - work.column);
        if (columns[work.column].kind == ColumnKind::Steps) return read_steps(i);
        if (!work.calculated) return read_cells(i);
        if (work.expression && fill_in(i)) find_column(i);
    }

    void find_column(std::size_t i) {
        const Work& work = work_[i];
        TableMaker& maker = tables_[*work.table].maker;
        auto found = ready(*work.expression, maker.places());
        if (!found) return set_problem(i, found.error());
        if (const auto problem = why_never_a_value(*found, angle_mode_)) {
            return set_problem(i, *problem);
        }
        TableMaker::Source& source = maker.source(work.column);
        source.decimal = uses_decimal(i);
        source.expression = has_derivative(*work.expression) ? written(work.expression) : nullptr;
        if (!source.expression) source.expression = work.expression;
        source.prepared = std::move(*found);
        const Uses uses = uses_of(*work.expression);
        if (uses.parameter) source.uses.push_back(0);
        for (const std::string& name : uses.variables) {
            const auto column = maker.places().find(name);
            if (column != maker.places().end()) source.uses.push_back(column->second);
        }
    }

    // The line with the curve whose values the column of `e` has: f(x), y(x) or f'(x), or x^2 + 1
    // if that is a line too.
    std::optional<std::size_t> curve_of_column(const Expression& e) const {
        const std::span lines(lines_.begin(), tables_.front().first_line);
        const auto found = [&lines](auto is_it) -> std::optional<std::size_t> {
            const auto line = std::ranges::find_if(lines, is_it);
            if (line == lines.end()) return std::nullopt;
            return static_cast<std::size_t>(line - lines.begin());
        };
        if (e.kind != Kind::Call || e.parts[0]->kind != Kind::Parameter) {
            if (!uses_of(e).parameter) return std::nullopt;
            return found([&, text = to_text(e)](const Line& line) {
                const auto i = static_cast<std::size_t>(&line - lines_.data());
                const ExpressionPtr& expression = work_[i].expression;  // none in X ~ N(0, 1)
                return line.has_curve() && expression && to_text(*expression) == text;
            });
        }
        const DerivativeName split = split_derivative_name(e.name);
        const auto defined = defined_in_.find(split.function);
        if (defined == defined_in_.end()) return std::nullopt;
        const std::size_t function = defined->second;
        if (split.order == 0) return function;
        return found([&, name = shown_function(e.name)](const Line& line) {  // a line f'(x)
            return line.kind == LineKind::Curve && line.curve_name == name &&
                   (!is_curve_of_y(e.name) || line.y_line == function);
        });
    }

    // "x from 0 to 2pi step pi/6".
    void read_steps(std::size_t i) {
        TableMaker& maker = tables_[*work_[i].table].maker;
        const TypedSteps& steps = *maker.typed().steps();
        std::array<double, 3> values{};
        bool decimal = false;
        std::size_t k = 0;
        for (const std::string* text : {&steps.from, &steps.to, &steps.step}) {
            const std::optional<double> value = value_of_text(i, *text);
            if (!value) return;
            values[k++] = *value;
            decimal = decimal || uses_decimal(i);
        }
        auto x =
            graph::x_values({.from = values[0], .to = values[1], .step = values[2]}, kMaxTableRows);
        if (!x) return wrong(i, x.error());
        maker.source(0).decimal = decimal;
        maker.set_steps(std::move(*x));
    }

    // Reads the cells of a typed column that are more than a plain number, such as pi/6 or a + 1.
    void read_cells(std::size_t i) {
        Work& work = work_[i];
        TableMaker& maker = tables_[*work.table].maker;
        const std::vector<std::size_t>& others = maker.typed().others(work.column);
        if (others.empty()) return;
        TableMaker::Source& source = maker.source(work.column);
        std::vector<double> values = maker.typed().numbers(work.column);
        bool words = std::ranges::all_of(values, [](double value) { return std::isnan(value); });
        for (const std::size_t row : others) {
            const std::string_view cell = maker.typed().cell(work.column, row);
            if (is_missing_mark(cell)) {
                source.words.insert(row);
                continue;
            }
            if (const std::optional<double> value = value_of_text(i, cell)) {
                values[row] = *value;
                source.expressions.emplace(row, work.expression);
                if (uses_decimal(i)) source.decimals.insert(row);
                words = false;
            } else {
                words = words && looks_like_words(cell);
                source.problems.emplace(row, std::move(lines_[i].problem));
            }
            lines_[i].kind = LineKind::Number;
            lines_[i].problem = {};
            lines_[i].missing.clear();
        }
        values.resize(maker.table().rows(), std::numeric_limits<double>::quiet_NaN());
        source.values = std::move(values);
        if (!words) return;
        maker.columns()[work.column].kind = ColumnKind::Words;
        for (const auto& [row, problem] : source.problems) source.words.insert(row);
        source.problems.clear();
    }

    // Mars, Trial 1 or 2024-01-05: in a column without a number, nothing is wrong with it.
    static bool looks_like_words(std::string_view cell) {
        if (is_date_or_time(cell)) return true;
        const std::vector<Token> tokens = all_tokens(cell);
        return tokens.front().kind == TokenKind::Word &&
               !std::ranges::contains(tokens, TokenKind::Equals, &Token::kind);
    }

    // What is typed in a cell, or as an end of the steps, which can use the names of the sheet. If
    // it has no value, line `i` says why; or else the line has its expression.
    std::optional<double> value_of_text(std::size_t i, std::string_view text) {
        Work& work = work_[i];
        work.expression.reset();
        if (text.starts_with('=')) text.remove_prefix(1);  // =2+3, as in a spreadsheet
        if (is_date_or_time(text)) {
            wrong(i, "Dates and times cannot be calculated with yet");
            return std::nullopt;
        }
        const Tokens tokens = tokenize(text);
        if (tokens.problem) {
            set_problem(i, *tokens.problem);
            return std::nullopt;
        }
        const auto expression = read(tokens.tokens, i);
        if (!expression) {
            set_problem(i, expression.error());
            return std::nullopt;
        }
        uses_angles_ = uses_angles_ || has_angles(tokens.tokens, i);
        if (uses_of(**expression).parameter) {
            wrong(i, "This needs a number for its x, as in y(2)");
            return std::nullopt;
        }
        work.expression = *expression;
        if (!fill_in(i)) {
            // Not "Mars is not defined", as of an a that a line could define.
            const bool word = tokens.tokens.size() == 2 && lines_[i].missing.size() == 1 &&
                              lines_[i].missing[0].size() > 1;
            if (word) lines_[i].problem.message = std::format("{} is not a number", text);
            return std::nullopt;
        }
        const auto value = number_of(*work.expression);
        if (!value) set_problem(i, value.error());
        return value ? std::optional(*value) : std::nullopt;
    }

    // The value of an expression whose names have their values.
    std::expected<double, Problem> number_of(const Expression& expression) const {
        const auto prepared = ready(expression);
        if (!prepared) return std::unexpected(prepared.error());
        std::optional<LineIntegral> none;
        const auto computed = with_integrals(prepared->expression, none);
        if (!computed) return std::unexpected(computed.error());
        const Prepared measured = measure(*computed);
        const auto value = evaluate(measured, angle_mode_);
        if (!value) return std::unexpected(why_no_value(measured, angle_mode_));
        return *value;
    }

    void finish_tables() {
        for (TableWork& work : tables_) {
            for (std::size_t c = 0; c < work.maker.columns().size(); ++c) {
                Line& line = lines_[work.first_line + c];
                const ExpressionPtr& formula = work_[work.first_line + c].expression;
                Column& column = work.maker.columns()[c];
                column.problem = std::move(line.problem);
                column.missing = std::move(line.missing);
                if (column.kind == ColumnKind::Calculated && formula) {
                    column.curve = curve_of_column(*formula);
                }
            }
            if (!work.maker.columns().empty()) work.maker.find_plotted();
        }
    }

    std::string curve_name_of(std::size_t i) const {
        if (lines_[i].kind == LineKind::Function) return lines_[i].name;
        const Expression& expression = *work_[i].expression;
        const bool call =
            expression.kind == Kind::Call && expression.parts[0]->kind == Kind::Parameter;
        if (!call) return "";
        return is_curve_of_y(expression.name) ? shown_function(expression.name) : expression.name;
    }

    // ---- Integrals (step 20) ----

    // The expression, with the value of each integral in its place (integral.hpp). If the
    // expression is one, `top` gets its ends, also when it has no value, and its area.
    std::expected<ExpressionPtr, Problem> with_integrals(const ExpressionPtr& e,
                                                         std::optional<LineIntegral>& top) const {
        if (e->kind == Kind::Integral) {
            std::array<double, 2> ends{};
            for (const std::size_t k : {0U, 1U}) {
                const Prepared end = measure(e->parts[k + 1]);
                const auto value = evaluate(end, angle_mode_);
                if (!value) return std::unexpected(why_no_value(end, angle_mode_));
                ends[k] = *value;
            }
            const auto [from, to] = ends;
            if (top) {
                top->from = from;
                top->to = to;
            }
            const Prepared integrand = measure(e->parts[0]);
            if (std::optional<Problem> problem = why_never_a_value(integrand, angle_mode_)) {
                return std::unexpected(std::move(*problem));
            }
            if (is_never_real(integrand, angle_mode_)) {
                return std::unexpected(Problem{
                    .message = "The values are not real numbers, so this integral cannot be "
                               "calculated yet"});
            }
            // A long expression takes longer for each value: about 0.1 s at most in all.
            const std::size_t most_values =
                std::clamp<std::size_t>(20'000'000 / integrand.steps, 20'000, kMostIntegrandValues);
            const auto value = integrate(integrand, angle_mode_, from, to, e->name, most_values);
            if (!value) return std::unexpected(Problem{.message = value.error()});
            if (top) {
                top->area = value->area;
                top->below = value->below;
            }
            return std::make_shared<const Expression>(
                Expression{.from = e->from, .to = e->to, .value = value->value});
        }
        Expression copy = *e;
        bool changed = false;
        std::optional<LineIntegral> none;
        for (ExpressionPtr& part : copy.parts) {
            const auto computed = with_integrals(part, none);
            if (!computed) return computed;
            changed = changed || *computed != part;
            part = *computed;
        }
        return changed ? std::make_shared<const Expression>(std::move(copy)) : e;
    }

    // What the graph needs for the integral of line `i`, which is just an integral, and whose
    // ends are known.
    void describe_integral(std::size_t i) {
        Line& line = lines_[i];
        LineIntegral& integral = *line.integral;
        Work& work = work_[i];
        const Expression& expression = *work.expression;
        if (!std::isnan(integral.area)) {
            integral.area_text = shown_value(integral.area, line.decimal).text;
        }
        // f(x) - g(x), for functions f and g of the sheet
        const Expression& integrand = *expression.parts[0];
        const auto function_line = [this](const Expression& e) -> std::optional<std::size_t> {
            if (e.kind != Kind::Call || e.parts[0]->kind != Kind::Parameter) return std::nullopt;
            const auto found = defined_in_.find(e.name);
            if (found == defined_in_.end() || !curves_[found->second].expression) {
                return std::nullopt;
            }
            return found->second;
        };
        if (integrand.kind == Kind::Subtract) {
            const auto first = function_line(*integrand.parts[0]);
            const auto second = function_line(*integrand.parts[1]);
            if (first && second && *first != *second) {
                integral.first = first;
                integral.second = second;
            }
        }
        // Where the ends are in the text: the last two parts between the commas of ∫( … ).
        const std::vector<Token>& tokens = work.tokens;
        const bool starts = tokens.size() > 2 &&
                            (tokens[0].kind == TokenKind::Integral ||
                             (tokens[0].kind == TokenKind::Word && tokens[0].text == "int")) &&
                            tokens[1].kind == TokenKind::Open;
        if (!starts) return;
        std::vector<std::pair<std::size_t, std::size_t>> parts;  // tokens from, up to
        int depth = 0;
        std::size_t start = 2;
        for (std::size_t k = 1; k < tokens.size(); ++k) {
            const TokenKind kind = tokens[k].kind;
            if (opens(kind)) ++depth;
            if (closes(kind)) --depth;
            if (kind == TokenKind::End || depth == 0) {
                parts.emplace_back(start, k);
                break;
            }
            if (kind == TokenKind::Comma && depth == 1) {
                parts.emplace_back(start, k);
                start = k + 1;
            }
        }
        if (parts.size() < 3) return;
        const auto place = [&](std::pair<std::size_t, std::size_t> part, const Expression& end,
                               std::size_t& from, std::size_t& to, bool& draggable) {
            if (part.first >= part.second) return;
            work.ends.push_back(
                {.tokens = {tokens.begin() + static_cast<std::ptrdiff_t>(part.first),
                            tokens.begin() + static_cast<std::ptrdiff_t>(part.second)}});
            from = tokens[part.first].from;
            to = tokens[part.second - 1].to;
            const Uses uses = uses_of(end);
            draggable = uses.variables.empty() && uses.functions.empty() && !uses.ans;
        };
        place(parts[parts.size() - 2], *expression.parts[1], integral.from_start, integral.from_end,
              integral.from_draggable);
        place(parts.back(), *expression.parts[2], integral.to_start, integral.to_end,
              integral.to_draggable);
    }

    // Whether `name` is used in an integral in the expression: a in ∫(a x, 0, 1).
    static bool inside_integral(const Expression& e, std::string_view name) {
        if (e.kind == Kind::Integral) return std::ranges::contains(uses_of(e).variables, name);
        return std::ranges::any_of(
            e.parts, [name](const ExpressionPtr& part) { return inside_integral(*part, name); });
    }

    // Whether line `i` has a number with a decimal point, or uses a line that has one.
    bool uses_decimal(std::size_t i) const {
        const std::vector<const Expression*> expressions = expressions_of(i);
        const Uses uses = uses_of_all(expressions);
        return !uses.columns.empty() ||  // numbers of a table are measured ones
               std::ranges::any_of(
                   uses.randoms, [this](const std::string& x) { return is_standard_normal(x); }) ||
               is_in(expressions, i, has_decimal, [this](std::size_t other) {
                   return lines_[other].decimal || work_[other].solution_is_rounded;
               });
    }

    // Whether `test` is true for one of the expressions of line `i`, or `is_in_line` for a line
    // that they use. Those lines are calculated already.
    template <class Test, class IsInLine>
    bool is_in(std::span<const Expression* const> expressions, std::size_t i, Test test,
               IsInLine is_in_line) const {
        if (std::ranges::any_of(expressions, [&](const Expression* e) { return test(*e); })) {
            return true;
        }
        const Uses uses = uses_of_all(expressions);
        const ColumnPlaces* const columns = columns_of(i);
        const auto is_in_name = [&](std::string_view name) {
            const auto found = defined_in_.find(name);
            return found != defined_in_.end() && is_in_line(found->second);
        };
        for (const std::string& name : uses.variables) {
            const bool column = columns != nullptr && columns->contains(name);
            if (!column && !is_letter_of(i, name) && is_in_name(name)) return true;
        }
        for (const std::string& name : uses.functions) {
            if (is_in_name(split_derivative_name(name).function)) return true;
        }
        for (const std::string& name : uses.randoms) {
            if (is_in_name(name)) return true;
        }
        return uses.ans && is_in_line(ans_line_[i]);
    }

    // "1, 2" for line `i`, P = (1, 2) or P(1, 2); "" if that is long.
    std::string_view coordinates_of(std::size_t i) const {
        const std::vector<Token>& tokens = work_[i].tokens;
        const auto open = std::ranges::find(tokens, TokenKind::Open, &Token::kind);
        const auto close = std::ranges::find_last(tokens, TokenKind::Close, &Token::kind);
        if (open == tokens.end() || close.empty()) return "";
        const std::string_view text = lines_[i].text;
        const std::string_view numbers =
            trimmed_cell(text.substr(open->to, close.front().from - open->to));
        return numbers.size() <= 16 ? numbers : "";
    }

    // The expressions of line `i`: what it calculates; for a fit, its sides; for an equation too,
    // with the ends of its range; for points, their coordinates.
    std::vector<const Expression*> expressions_of(std::size_t i) const {
        const Work& work = work_[i];
        if (work.fit && work.fit->right) return {work.fit->left.get(), work.fit->right.get()};
        std::vector<const Expression*> expressions;
        if (!work.letters.empty() && work.expression) {
            for (const WrittenEquation& condition : work.conditions) {
                expressions.push_back(condition.left.get());
                expressions.push_back(condition.right.get());
                for (const auto& [name, numbers] : condition.randoms) {
                    for (const ExpressionPtr& number : numbers) expressions.push_back(number.get());
                }
            }
        } else if (work.expression) {
            expressions.push_back(work.expression.get());
        }
        for (const WrittenEquation& equation : work.system) {
            expressions.push_back(equation.left.get());
            expressions.push_back(equation.right.get());
        }
        for (const ExpressionPtr& number : work.numbers) expressions.push_back(number.get());
        for (const auto& [x, y] : work.coordinates) {
            expressions.push_back(x.get());
            expressions.push_back(y.get());
        }
        if (work.right) expressions.push_back(work.right.get());
        if (work.from) expressions.push_back(work.from->expression.get());
        if (work.to) expressions.push_back(work.to->expression.get());
        return expressions;
    }

    Uses uses_of_line(std::size_t i) const { return uses_of_all(expressions_of(i)); }

    // See Line::needs.
    std::vector<std::string> names_needed(std::size_t i) const {
        const Uses uses = uses_of_line(i);
        std::vector<std::string> names;
        const auto add = [&names](std::string_view name) {
            if (!std::ranges::contains(names, name)) names.emplace_back(name);
        };
        const auto add_defined = [&](std::string_view name) {
            if (defined_in_.contains(name)) add(name);
        };
        for (const std::string& name : uses.variables) {
            if (!is_letter_of(i, name)) add_defined(name);
        }
        for (const std::string& name : uses.functions) {
            const std::string_view function = split_derivative_name(name).function;
            is_curve_of_y(function) ? add("y") : add_defined(function);
        }
        for (const std::string& name : uses.randoms) add_defined(name);
        for (const ColumnCode code : uses.columns) {
            add(table_names_[code.table].columns[code.column].name);
        }
        if (uses.ans) add(kAns);
        return names;
    }

    // ---- Angles (step 21) ----

    bool in_degrees() const { return angle_mode_ == expr::AngleMode::Degrees; }

    bool has_angles(const std::vector<Token>& tokens, std::size_t i) const {
        return !tokens.empty() && sheet::uses_angles(tokens, names_of(i), work_[i].parameter);
    }

    // Whether the expressions, which are in line `i`, have an angle in radians, such as pi/6. Where
    // angles are in degrees, 180/pi is none: it makes degrees of an angle in radians.
    bool is_in_radians(std::span<const Expression* const> expressions, std::size_t i) const {
        return is_in(expressions, i, in_degrees() ? has_pi_above : has_radians,
                     [this](std::size_t other) { return work_[other].radians; });
    }

    // In a textbook, u · v is the dot product of two vectors, u × v their cross product and |u| the
    // length of one. But they are lists, so line `i`, which has a result, calculates number by
    // number: then the user should know.
    std::optional<LineHint> vector_hint(std::size_t i) const {
        if (has_open_bracket(work_[i].tokens) || has_open_bracket(work_[i].right_tokens) ||
            lines_[i].kind == LineKind::Equation) {
            return std::nullopt;  // it is still typed, or compares two lists
        }
        const std::string_view text = lines_[i].text;
        for (const Expression* const e : expressions_of(i)) {
            const Expression* const found = calculated_with_vectors(*e, i);
            if (found == nullptr) continue;
            const auto part = [&](std::size_t k) { return input_text(*found->parts[k]); };
            const bool is_product = found->parts.size() == 2;
            const std::string inside = is_product ? std::format("({}, {})", part(0), part(1))
                                                  : std::format("({})", part(0));
            std::string before(text.substr(0, found->from));
            const auto last = static_cast<unsigned char>(before.empty() ? ' ' : before.back());
            if (std::isalnum(last) || last >= 0x80) before += ' ';  // a|u| becomes a norm(u)
            const auto written = [&](std::string_view name) {
                return std::format("{}{}{}{}", before, name, inside, text.substr(found->to));
            };
            const auto button = [&](std::string_view name, std::string_view title) {
                return inside.size() <= 12 ? std::format("{}{}", name, inside) : std::string(title);
            };
            LineHint hint;
            if (is_product) {
                hint = {.message = "Number by number. For vectors:",
                        .written = written("dot"),
                        .write_button = button("dot", "Dot Product")};
                if (length_of(*found->parts[0]) == 3) {
                    hint.other_written = written("cross");
                    hint.other_button = button("cross", "Cross Product");
                }
            } else {
                hint = {.message = "Number by number. The length of a vector:",
                        .written = written("norm"),
                        .write_button = button("norm", "Length")};
            }
            if (written("cross").size() > expr::kMaxInputLength) return std::nullopt;
            return hint;
        }
        return std::nullopt;
    }

    // The first product in `e`, a part of line `i`, of two lists that have 2 numbers each, or 3,
    // and a · between them, or the first absolute value of such a list. Not where a list is needed,
    // as in sum(u · v), which is the dot product, (u · v)[1] and [u · v; 1, 2, 3], nor with an x.
    const Expression* calculated_with_vectors(const Expression& e, std::size_t i) const {
        if (e.kind == Kind::Special || e.kind == Kind::Index || e.kind == Kind::List ||
            e.kind == Kind::Integral || e.kind == Kind::Derivative) {
            return nullptr;
        }
        for (const ExpressionPtr& part : e.parts) {
            if (const Expression* const found = calculated_with_vectors(*part, i)) return found;
        }
        if (e.to == 0 || depends(e)) return nullptr;
        if (e.kind == Kind::Builtin && e.builtin->id == expr::Builtin::Abs) {
            const std::size_t length = length_of(*e.parts[0]);
            return length == 2 || length == 3 ? &e : nullptr;
        }
        if (e.kind != Kind::Multiply) return nullptr;
        const Expression& left = *e.parts[0];
        const Expression& right = *e.parts[1];
        const auto is_sign = [&](const Token& token) {
            return token.kind == TokenKind::Times && token.from >= left.to &&
                   token.to <= right.from;
        };
        if (!std::ranges::any_of(work_[i].tokens, is_sign) &&
            !std::ranges::any_of(work_[i].right_tokens, is_sign)) {
            return nullptr;  // u v
        }
        const std::size_t length = length_of(left);
        return (length == 2 || length == 3) && length_of(right) == length ? &e : nullptr;
    }

    // How many numbers the list has that `e`, a part of a line whose names have their values,
    // stands for; 0 if it is none.
    std::size_t length_of(const Expression& e) const {
        if (!is_list(e, &values_)) return 0;
        const auto prepared = with_names(e, values_);
        if (!prepared || has_matrices(*prepared->expression)) return 0;
        const auto found = without_lists(prepared->expression, values_, angle_mode_, integrals());
        return found && found->list ? found->list->numbers.size() : 0;
    }

    // Whether an angle of line `i`, which has a result, was most likely meant in degrees where
    // angles are in radians, or the other way around: then the user should know.
    std::optional<LineHint> angle_hint(std::size_t i) const {
        const Work& work = work_[i];
        std::vector<const std::vector<Token>*> written{&work.tokens, &work.right_tokens};
        for (const WrittenEquation& equation : work.system) {
            written.push_back(&equation.left_tokens);
            written.push_back(&equation.right_tokens);
        }
        std::vector<OddAngle> odd;
        for (const std::vector<Token>* tokens : written) {
            if (tokens->empty()) continue;
            for (WrittenAngle& angle : angles_in(*tokens, names_, work.parameter)) {
                const std::optional<AngleValue> found = value_of(angle, i);
                if (!found) continue;
                const double size = std::abs(found->value.value_or(0));
                const bool like_degrees = !found->radians && size >= 10 && size <= 360;
                if (in_degrees() ? found->radians : like_degrees) {
                    odd.push_back({std::move(angle), found->value});
                }
            }
        }
        if (lines_[i].wave) {
            // 0 ≤ x ≤ 10 is fine in radians, so one end has to be 90, 180 or such.
            std::vector<OddAngle> ends;
            bool like_degrees = false;
            for (const WrittenAngle& end : work.ends) {
                const std::optional<AngleValue> found = value_of(end, i);
                if (!found || found->radians != in_degrees() || found->value == 0) continue;
                const double size = std::abs(found->value.value_or(0));
                if (size >= 45 && size <= 720 && std::fmod(size, 45) == 0) like_degrees = true;
                ends.push_back({end, found->value});
            }
            if (in_degrees() || like_degrees) std::ranges::move(ends, std::back_inserter(odd));
        }
        if (odd.empty()) return std::nullopt;
        LineHint hint = hint_about(odd, lines_[i].text, angle_mode_);
        // The integral of sin(x) from 0 to 90° is 1, but in degrees the one from 0 to 90 is 57.3.
        if (lines_[i].integral && !in_degrees()) hint.use_button.clear();
        return hint;
    }

    struct AngleValue {
        std::optional<double> value{};  // nothing if it changes with x
        bool radians = false;
    };
    // An angle of line `i`, whose names have their values. Nothing if it has a °, because then it
    // is right as it is.
    std::optional<AngleValue> value_of(const WrittenAngle& angle, std::size_t i) const {
        if (std::ranges::contains(angle.tokens, TokenKind::Degree, &Token::kind)) {
            return std::nullopt;
        }
        std::vector<Token> tokens = angle.tokens;
        tokens.push_back({TokenKind::End});
        const auto expression = read(tokens, i);
        if (!expression) return std::nullopt;
        const std::array<const Expression*, 1> all{expression->get()};
        AngleValue found{.radians = is_in_radians(all, i)};
        const Uses uses = uses_of(**expression);
        // The t of ∫(sin(30t), 0, 1) has no value.
        const auto has_value = [this](const std::string& name) {
            return values_.variables.contains(name) || values_.functions.contains(name);
        };
        if (uses.parameter || uses.integral || !std::ranges::all_of(uses.variables, has_value) ||
            !std::ranges::all_of(uses.functions, has_value) ||
            !std::ranges::all_of(uses.columns, [this](const ColumnCode code) {
                return values_.columns.contains(code);
            })) {
            return found;
        }
        const auto prepared = ready(**expression);
        if (!prepared) return found;
        if (const auto value = evaluate(*prepared, angle_mode_)) found.value = *value;
        return found;
    }

    Angle angle_of(const Expression& e, std::size_t i) const {
        if (in_degrees()) return Angle::None;
        if (degrees_of(e) != nullptr) return Angle::Pi;  // 30°
        const auto part = [&](std::size_t k) { return angle_of(*e.parts[k], i); };
        switch (e.kind) {
            case Kind::Constant:
                return e.builtin->id == expr::Builtin::Pi ? Angle::Pi : Angle::None;
            case Kind::Builtin:
                return gives_angle(*e.builtin) ? Angle::Inverse : Angle::None;
            case Kind::Special:
                return e.special->id == SpecialId::Angle ? Angle::Inverse : Angle::None;
            case Kind::Variable:
                return work_[defined_in_.at(e.name)].angle;
            case Kind::Ans:
                return work_[ans_line_[i]].angle;
            case Kind::Negate:
                return part(0);
            case Kind::Add:
            case Kind::Subtract: {
                const Angle first = part(0);
                const Angle second = part(1);
                if (first == Angle::None || second == Angle::None) return Angle::None;
                return std::max(first, second);
            }
            // An angle times a length is no angle, so only numbers.
            case Kind::Multiply:
                return is_ratio(*e.parts[1])   ? part(0)
                       : is_ratio(*e.parts[0]) ? part(1)
                                               : Angle::None;
            case Kind::Divide:
                return is_ratio(*e.parts[1]) ? part(0) : Angle::None;
            default:
                return Angle::None;
        }
    }

    // asin(1/2) is π/6 ≈ 0.5235987756 = 30°.
    static void add_degrees(ShownValue& shown, double radians) {
        const double degrees = radians * 180 / std::numbers::pi;
        const std::optional<ExactNumber> exact = find_exact(degrees);
        const bool equal = exact && shows_exactly(*exact);
        const std::string text = expr::format_for_display(degrees) + "°";
        shown.formula = row({std::move(shown.formula),
                             sign(equal ? "=" : "≈"),
                             number_formula(degrees),
                             {.kind = FormulaKind::Number, .text = "°"}});
        shown.text += (equal ? " = " : " ≈ ") + text;
        shown.copies.push_back(text);
    }

    // ---- Equations (step 20) ----

    // Line `i` is an equation, whose = is tokens[equals]. What is after it can end with a range,
    // after a comma that is not inside parentheses: sin(x) = 1/2, 0 ≤ x ≤ 2pi.
    void split_equation(std::size_t i, std::vector<Token> tokens, std::size_t equals) {
        Work& work = work_[i];
        const Token end = tokens.back();
        std::size_t comma = tokens.size() - 1;
        int depth = 0;
        for (std::size_t k = equals + 1; k + 1 < tokens.size(); ++k) {
            if (opens(tokens[k].kind)) ++depth;
            if (closes(tokens[k].kind)) --depth;
            if (tokens[k].kind == TokenKind::Comma && depth == 0) {
                comma = k;
                break;
            }
        }
        const auto at = [&tokens](std::size_t k) {
            return tokens.begin() + static_cast<std::ptrdiff_t>(k);
        };
        work.tokens.assign(tokens.begin(), at(equals));
        work.tokens.push_back(end);
        work.right_tokens.assign(at(equals + 1), at(comma));
        work.right_tokens.push_back(end);
        if (comma + 1 < tokens.size()) {
            // x^2 = 1,000, x > 0; but in sin(x) = 1/2,0 ≤ x ≤ 2pi the 0 begins a range
            const auto part_end =
                std::ranges::find(at(comma + 1), tokens.end(), TokenKind::Comma, &Token::kind);
            const bool is_range =
                std::ranges::any_of(at(comma + 1), part_end, is_comparison, &Token::kind);
            const auto problem = is_range ? std::nullopt : number_with_comma(tokens, comma);
            if (problem) {
                work.tokens.clear();  // nothing to calculate
                return set_problem(i, *problem);
            }
            work.range_tokens.assign(at(comma + 1), tokens.end());
        }
    }

    // Reads the sides of equation `i`, and its range. The unknown is x, or else the one name in
    // the sides that no line defines: 2r + 3 = 11 is about r. Then the sides are read again, with
    // it as their parameter.
    void read_equation(std::size_t i) {
        Line& line = lines_[i];
        Work& work = work_[i];
        if (!read_sides(i)) return;
        const std::array<const Expression*, 2> sides{work.expression.get(), work.right.get()};
        const Uses uses = uses_of_all(sides);
        if (uses.parameter) {
            line.unknown = "x";
        } else {
            std::vector<std::string> undefined;
            for (const std::string& name : uses.variables) {
                if (!names_.variables.contains(name) && !looks_like_power(name)) {
                    undefined.push_back(name);
                }
            }
            if (undefined.size() == 1) {
                const std::string& unknown = undefined.front();
                if (inside_integral(*work.expression, unknown) ||
                    inside_integral(*work.right, unknown)) {
                    work.expression.reset();  // nothing to calculate
                    return wrong(i, std::format("{} is inside an integral, so this equation "
                                                "cannot be solved yet",
                                                shown_name(unknown)));
                }
                work.parameter = unknown;
                line.unknown = work.parameter;
                if (!read_sides(i)) return;
            }
        }
        if (!work.range_tokens.empty() && !read_range(i)) {
            work.expression.reset();  // nothing to calculate
            return;
        }
        line.formula = formula_of_line(i);
    }

    bool read_sides(std::size_t i) {
        Work& work = work_[i];
        const auto left = read(work.tokens, i);
        const auto right = read(work.right_tokens, i);
        if (!left || !right) {
            set_problem(i, !left ? left.error() : right.error());
            work.expression.reset();  // nothing to calculate, even if a first reading had
            work.right.reset();
            return false;
        }
        work.expression = *left;
        work.right = *right;
        return true;
    }

    // Reads the range of equation `i`: 0 ≤ x ≤ 2pi, x > 0, 0 < x, 2pi ≥ x ≥ 0. Returns false if it
    // cannot be read; then the line says why.
    bool read_range(std::size_t i) {
        Line& line = lines_[i];
        Work& work = work_[i];
        // The pieces between the signs <, ≤, > and ≥.
        std::vector<std::vector<Token>> pieces(1);
        std::vector<TokenKind> signs;
        int depth = 0;
        for (const Token& token : work.range_tokens) {
            if (token.kind == TokenKind::End) break;
            if (opens(token.kind)) ++depth;
            if (closes(token.kind)) --depth;
            if (depth == 0 && is_comparison(token.kind)) {
                signs.push_back(token.kind);
                pieces.emplace_back();
            } else {
                pieces.back().push_back(token);
            }
        }
        const std::string unknown = line.unknown.empty() ? "x" : line.unknown;
        const std::string example = std::format("0 ≤ {} ≤ 10", unknown);
        const std::string range_expected =
            std::format("After the comma goes a range, as in {}", example);
        if (signs.empty()) {
            const bool nothing = pieces[0].empty();
            const std::string another = "After the comma goes another equation, as in x - y = 1";
            unfinished(i, !has_two_unknowns(i) ? range_expected
                          : nothing            ? another
                                               : needs_equals(1));
            return false;
        }
        const auto empty = std::ranges::find_if(pieces, &std::vector<Token>::empty);
        if (empty != pieces.end()) {  // 0 ≤ x ≤ is not finished
            const auto k = static_cast<std::size_t>(empty - pieces.begin());
            unfinished(i, std::format("Something is missing {} {}", k == 0 ? "before" : "after",
                                      comparison_sign(signs[k == 0 ? 0 : k - 1])));
            return false;
        }
        if (signs.size() > 2) {
            wrong(i, range_expected);
            return false;
        }
        if (line.unknown.empty()) {
            wrong(i, "This equation has no unknown, so it needs no range");
            return false;
        }
        const auto is_unknown = [&line](const std::vector<Token>& piece) {
            return piece.size() == 1 && piece[0].kind == TokenKind::Word &&
                   piece[0].text == line.unknown;
        };
        std::size_t at = pieces.size();  // the piece that is the unknown
        if (is_unknown(pieces[1])) at = 1;
        if (signs.size() == 1 && at == pieces.size() && is_unknown(pieces[0])) at = 0;
        if (at == pieces.size()) {
            wrong(i, std::format("The range must be for {}, as in {}", unknown, example));
            return false;
        }
        if (signs.size() == 2 && is_less(signs[0]) != is_less(signs[1])) {
            wrong(i, std::format("A range goes one way, as in {}", example));
            return false;
        }
        std::vector<Formula> parts;
        for (std::size_t k = 0; k < pieces.size(); ++k) {
            if (k > 0) parts.push_back(sign(comparison_sign(signs[k - 1])));
            if (k == at) {
                parts.push_back(name_formula(unknown));
                continue;
            }
            pieces[k].push_back({TokenKind::End});
            const auto end = read(pieces[k], i);
            if (!end) {
                set_problem(i, end.error());
                return false;
            }
            if (uses_of(**end).parameter) {
                wrong(i, std::format("An end of the range cannot use {}", unknown));
                return false;
            }
            parts.push_back(formula_of(**end));
            // The sign between this end and the unknown: 0 < x is a start, and so is x > 0.
            const TokenKind between = k < at ? signs[k] : signs[k - 1];
            const bool start = is_less(between) == (k < at);
            (start ? work.from : work.to) =
                End{.expression = *end,
                    .included = !(between == TokenKind::Less || between == TokenKind::Greater)};
            work.ends.push_back({.tokens = {pieces[k].begin(), pieces[k].end() - 1}});
        }
        work.range_formula = row(std::move(parts));
        return true;
    }

    // Whether A B = B A or A^-1 [5, 1] = [2, 1] is true. Returns false if the equation `i` is not
    // one of matrices.
    bool check_matrices(std::size_t i) {
        Work& work = work_[i];
        if (lines_[i].unknown == kTransposed) {  // (A B)^T = B^T A^T
            const ExpressionPtr left = with_transposed(work.expression, values_);
            const ExpressionPtr right = with_transposed(work.right, values_);
            if (!uses_of(*left).parameter && !uses_of(*right).parameter) {
                work.expression = left;
                work.right = right;
                lines_[i].unknown.clear();
            }
        }
        const auto left = with_names(*work.expression, values_);
        const auto right = with_names(*work.right, values_);
        if (!left || !right) return false;  // solve_equation() says why
        const ExpressionPtr& a = left->expression;
        const ExpressionPtr& b = right->expression;
        const bool numbers = !is_matrix_or_list(*a) && !is_matrix_or_list(*b);
        if (numbers || (!has_matrices(*a) && !has_matrices(*b))) return false;
        if (!lines_[i].unknown.empty() || !is_matrix_or_list(*a) || !is_matrix_or_list(*b)) {
            wrong(i, "An equation with a matrix cannot be solved yet. For A x = b, write A^-1 b");
            return true;
        }
        const auto found = compared(a, b, values_, angle_mode_, integrals());
        if (!found) {
            set_problem(i, found.error());
        } else {
            show_rows(i, {shown_words(*found == Equality::Same         ? "true"
                                      : *found == Equality::SameDigits ? "true, but for rounding"
                                                                       : "false")});
        }
        return true;
    }
    static bool is_matrix_or_list(const Expression& prepared) {
        return value_kind(prepared) != ValueKind::Number;
    }

    // The solutions of equation `i`, whose names have their values now; or for an equation
    // without an unknown, whether it is true.
    void solve_equation(std::size_t i) {
        Line& line = lines_[i];
        const Work& work = work_[i];
        line.decimal = uses_decimal(i);
        if (check_matrices(i)) return;
        auto left = ready(*work.expression);
        if (!left) return set_problem(i, left.error());
        auto right = ready(*work.right);
        if (!right) return set_problem(i, right.error());
        if (left->steps + right->steps >= kMaxSteps ||
            std::max(left->depth, right->depth) >= kMaxDepth) {
            return wrong(i, "This takes too long to calculate");
        }
        std::optional<LineIntegral> none;
        std::optional<Problem> not_real;  // why a side has no value among the real numbers
        for (Prepared* side : {&*left, &*right}) {
            const auto computed = with_integrals(side->expression, none);
            if (!computed) return set_problem(i, computed.error());
            *side = measure(*computed);
            const auto problem = why_never_a_value(*side, angle_mode_);
            if (!problem) continue;
            // But z^2 = sqrt(-4) is z^2 = 2i.
            if (side->complex) return set_problem(i, *problem);
            side->complex = true;
            if (why_never_a_value(*side, angle_mode_)) return set_problem(i, *problem);
            if (!not_real) not_real = problem;
        }
        if (line.unknown.empty()) {
            return show_rows(i, {check(*left, *right, angle_mode_)});
        }
        Interval range;
        for (const bool start : {true, false}) {
            const std::optional<End>& end = start ? work.from : work.to;
            if (!end) continue;
            const auto value = number_of(*end->expression);
            if (!value) return set_problem(i, value.error());
            (start ? range.from : range.to) = *value;
            (start ? range.from_included : range.to_included) = end->included;
        }
        if (!(range.from < range.to) &&
            !(range.from == range.to && range.from_included && range.to_included)) {
            return wrong(i, "There is no number in this range");
        }
        Solutions solved = solve(*left, *right, angle_mode_, range);
        if (solved.outcome == Solutions::Outcome::TooMany) {
            return set_problem(i, {.message = too_many(line.unknown, range), .unfinished = true});
        }
        if (solved.outcome == Solutions::Outcome::Along) {
            return wrong(i, std::format("Some solutions are all the numbers along a piece of the "
                                        "{} axis, which cannot be shown yet",
                                        line.unknown));
        }
        if (solved.outcome == Solutions::Outcome::NotSolved) {
            if (not_real) return set_problem(i, *not_real);
            return wrong(i, solved.polynomial
                                ? "The solutions of this equation cannot be calculated accurately"
                                : "An equation with complex numbers can only be solved if it is a "
                                  "polynomial");
        }
        line.solutions = solved.list;
        line.wave = is_wave(*left->expression) || is_wave(*right->expression);
        // A z in normalpdf(z) = 0.1 is always a real number.
        const bool only_real =
            !solved.polynomial && (needs_real(*left->expression) || needs_real(*right->expression));
        const bool with_complex =
            !only_real && (line.unknown == "z" || left->complex || right->complex);
        set_solution(i, solved, !with_complex);
        if (with_complex) {
            show_all_solutions(i, solved);
        } else {
            offer_complex_solutions(i, solved);
        }
        if (!says_solution(i, solved)) {
            show_rows(i, solution_rows(solved, line.unknown, line.decimal));
        }
    }

    // Whether a function in it only takes real numbers, as nCr and normalcdf do.
    static bool needs_real(const Expression& e) {
        return (e.kind == Kind::Special && !takes_complex(e.special->id)) ||
               std::ranges::any_of(e.parts,
                                   [](const ExpressionPtr& part) { return needs_real(*part); });
    }

    // Most users only want the real solutions of an equation about x. If it has others too, a
    // button shows them; if it has only others, they are below "No real solution".
    void offer_complex_solutions(std::size_t i, Solutions& solved) {
        if (solved.list.empty() || solved.complex.empty()) return;
        Line& line = lines_[i];
        if (std::ranges::contains(all_solutions_, i)) {
            line.complex_button = "Show Only Real Solutions";
            return;
        }
        std::size_t count = 0;
        for (const ComplexSolution& solution : solved.complex) count += solution.count();
        line.complex_button = std::format("Show {} Complex Solutions", count);
        solved.complex.clear();
    }

    // An equation about z, or with complex numbers in it, has all its solutions, and those for z
    // are points on the graph.
    void show_all_solutions(std::size_t i, Solutions& solved) {
        using Outcome = Solutions::Outcome;
        Line& line = lines_[i];
        if (solved.has_complex) {
            if (!solved.complex.empty()) solved.outcome = Outcome::Found;
        } else if (solved.outcome != Outcome::Every && !work_[i].from && !work_[i].to) {
            if (solved.outcome == Outcome::None) solved.outcome = Outcome::NoReal;
            line.note = LineNote{
                .message = solved.polynomial
                               ? "The solutions that are not real cannot be calculated accurately"
                               : "Only real solutions are looked for here, because this is not a "
                                 "polynomial"};
        }
        const auto is_periodic = [](const Solution& solution) { return solution.period != 0; };
        if (line.unknown != "z" || std::ranges::any_of(solved.list, is_periodic)) return;
        for (const Solution& solution : solved.list) line.points.push_back({solution.value, 0});
        for (const ComplexSolution& solution : solved.complex) {
            const auto [re, im] = solution.value;
            line.points.push_back({re, im});
            if (solution.both) line.points.push_back({re, -im});
        }
        line.constant = stands_alone(uses_of_line(i));
    }

    // Whether equation `i` is nothing but its solution, as x = 2 and x = 2i are.
    bool says_solution(std::size_t i, const Solutions& solved) const {
        const Work& work = work_[i];
        if (work.expression->kind != Kind::Parameter || work.range_formula) return false;
        if (is_plain_number(*work.right)) return true;
        if (!solved.list.empty() || solved.complex.size() != 1) return false;
        const Formula typed = formula_of(*work.right);
        return !shown_complex({.value = solved.complex.front().value}, lines_[i].decimal, &typed);
    }

    static std::string too_many(const std::string& unknown, const Interval& range) {
        if (range.bounded()) {
            return "There are too many solutions in this range to list. Make it smaller";
        }
        const std::string example = std::format("0 ≤ {} ≤ 10", unknown);
        if (std::isfinite(range.from) || std::isfinite(range.to)) {
            return std::format(
                "There are too many solutions to list. Give the range two ends, "
                "as in {}",
                example);
        }
        return std::format(
            "There are too many solutions to list. After a comma, add a range "
            "such as {}",
            example);
    }

    void show_rows(std::size_t i, std::vector<ShownValue> rows) {
        Line& line = lines_[i];
        line.result_text.clear();
        for (const ShownValue& shown : rows) {
            if (!line.result_text.empty()) line.result_text += "; ";
            line.result_text += shown.text;
        }
        line.rows = std::move(rows);
    }

    // ---- Systems of equations (step 23) ----

    // "The second equation needs its =", for the one with the index 1
    static std::string needs_equals(std::size_t equation) {
        constexpr std::array<std::string_view, 9> kNames{
            "first", "second", "third", "fourth", "fifth", "sixth", "seventh", "eighth", "ninth"};
        return std::format("The {} equation needs its =",
                           equation < kNames.size() ? kNames[equation] : "last");
    }

    // Finds out whether line `i` has more than one equation, as 2x + y = 5, x - y = 1 does. Then
    // this takes them apart, or says what is wrong with them.
    bool find_system(std::size_t i, const Tokens& read) {
        const std::vector<Token>& tokens = read.tokens;
        const std::vector<LinePart> parts = equations_in(tokens);
        if (parts.empty()) return false;
        Work& work = work_[i];
        work.is_system = true;
        if (are_definitions(tokens, parts)) {  // a = 2, b = 3
            const bool defined = define(i, std::span(tokens).first(parts[0].equals));
            if (defined || lines_[i].problem.message.empty()) {
                wrong(i, "Each name needs a line of its own", tokens[parts[1].from].from,
                      tokens[tokens.size() - 2].to);
            }
            return true;
        }
        lines_[i].kind = LineKind::Equation;
        if (read.problem) {
            set_problem(i, *read.problem);
            return true;
        }
        std::vector<WrittenEquation> equations;
        const auto at = [&tokens](std::size_t k) {
            return tokens.begin() + static_cast<std::ptrdiff_t>(k);
        };
        for (std::size_t k = 0; k < parts.size(); ++k) {
            const auto [from, equals, to] = parts[k];
            const std::span<const Token> written = std::span(tokens).subspan(from, to - from);
            const bool last = k + 1 == parts.size();
            // The end of the line comes too early, or something is wrong in the middle of it.
            const auto stop = [&](std::string message) {
                if (last) {
                    unfinished(i, std::move(message));
                } else {
                    wrong(i, std::move(message), tokens[from].from, tokens[to].to);
                }
                return true;
            };
            if (!parts[k].is_equation()) {
                if (k > 0) {
                    if (const auto problem = number_with_comma(tokens, from - 1)) {  // 1,000
                        set_problem(i, *problem);
                        return true;
                    }
                }
                if (written.empty()) {
                    return stop(last ? "After the comma goes another equation"
                                     : "There is nothing between these commas");
                }
                if (std::ranges::any_of(written, is_comparison, &Token::kind)) {
                    wrong(i, "More than one equation cannot have a range yet", written.front().from,
                          written.back().to);
                    return true;
                }
                return stop(needs_equals(k));
            }
            if (equals == from) return stop("Something is missing before =");
            if (equals + 1 == to) return stop("Something is missing after =");
            WrittenEquation next{.left_tokens = {at(from), at(equals)},
                                 .right_tokens = {at(equals + 1), at(to)}};
            next.left_tokens.push_back({TokenKind::End});
            next.right_tokens.push_back({TokenKind::End});
            equations.push_back(std::move(next));
        }
        work.system = std::move(equations);
        return true;
    }

    // Reads the equations of line `i`, and finds their unknowns: x, y and all other names that have
    // no value.
    void read_system(std::size_t i) {
        Work& work = work_[i];
        work.names = names_with_y_;
        const auto stop = [&](Problem problem) {
            work.system.clear();  // nothing to calculate
            set_problem(i, std::move(problem));
        };
        Uses uses;
        for (;;) {
            for (WrittenEquation& equation : work.system) {
                const auto left = read(equation.left_tokens, i);
                const auto right = read(equation.right_tokens, i);
                if (!left || !right) return stop(!left ? left.error() : right.error());
                equation.left = *left;
                equation.right = *right;
            }
            uses = uses_of_all(expressions_of(i));
            // Now that the unknowns have names, ab can be a times b. So the short names come first.
            std::vector<std::string> undefined;
            for (const std::string& name : uses.variables) {
                if (!work.names->variables.contains(name)) undefined.push_back(name);
            }
            if (undefined.empty()) break;
            const std::size_t shortest = std::ranges::min(undefined, {}, &std::string::size).size();
            for (const std::string& name : undefined) {
                if (name.size() == shortest) work.names->variables.insert(name);
            }
        }
        if (uses.parameter) work.unknowns.push_back("x");
        for (const std::string& name : uses.variables) {
            if (names_.variables.contains(name) || is_lonely_power(name, uses.variables)) continue;
            work.unknowns.push_back(name);
        }
        std::ranges::sort(work.unknowns, {}, order_of_unknown);
        std::vector<Formula> rows;
        for (const WrittenEquation& equation : work.system) {
            for (const std::string& name : work.unknowns) {
                if (!inside_integral(*equation.left, name) &&
                    !inside_integral(*equation.right, name)) {
                    continue;
                }
                return stop({.message = std::format("{} is inside an integral, so these equations "
                                                    "cannot be solved yet",
                                                    shown_name(name))});
            }
            rows.push_back(
                row({formula_of(*equation.left), sign("="), formula_of(*equation.right)}));
        }
        lines_[i].formula = Formula{.kind = FormulaKind::System, .parts = std::move(rows)};
    }

    // x2 is x², unless there is an x1 or x3 beside it.
    static bool is_lonely_power(const std::string& name, const std::vector<std::string>& names) {
        return looks_like_power(name) &&
               std::ranges::none_of(names, [&name](const std::string& other) {
                   return other != name && other.size() == 2 && other[0] == name[0] &&
                          other[1] >= '0' && other[1] <= '9';
               });
    }

    // x, y and z come first, and then the others, x2 before x10. Where the unknowns are not all
    // found, the first ones depend on the last ones: x + y = a, x - y = 1 has x = a/2 + 1/2.
    static std::tuple<int, std::string, std::size_t, std::string> order_of_unknown(
        const std::string& name) {
        const std::size_t letters = name.find_last_not_of("0123456789") + 1;
        const std::string digits = name.substr(letters);
        const int place = name == "x" ? 0 : name == "y" ? 1 : name == "z" ? 2 : 3;
        return {place, name.substr(0, letters), digits.size(), digits};
    }

    // The solution of the equations of line `i`, whose other names have their values now.
    void find_unknowns_of(std::size_t i) {
        Line& line = lines_[i];
        const Work& work = work_[i];
        line.decimal = uses_decimal(i);
        ColumnPlaces places;
        std::optional<std::size_t> x;
        for (std::size_t k = 0; k < work.unknowns.size(); ++k) {
            if (work.unknowns[k] == work.parameter) {
                x = k;
            } else {
                places.emplace(work.unknowns[k], k);
            }
        }
        std::vector<LinearForm> forms;
        for (const WrittenEquation& equation : work.system) {
            const auto prepared =
                ready(Expression{.kind = Kind::Subtract, .parts = {equation.left, equation.right}},
                      places);
            if (!prepared) return set_problem(i, prepared.error());
            std::optional<LineIntegral> none;
            const auto computed = with_integrals(prepared->expression, none);
            if (!computed) return set_problem(i, computed.error());
            auto form = linear_form(*computed, work.unknowns.size(), angle_mode_, x);
            if (!form) return cannot_solve(i, form.error(), prepared->complex);
            forms.push_back(std::move(*form));
        }
        using Outcome = SystemSolution::Outcome;
        const SystemSolution solution = solve_system(forms, work.unknowns.size());
        if (solution.outcome == Outcome::NotAccurate) {
            return wrong(i, "The solution of these equations cannot be calculated accurately");
        }
        if (solution.outcome == Outcome::None || work.unknowns.empty()) {
            const bool none = solution.outcome == Outcome::None;
            work_[i].why_no_solution = "The equations above have no solution";
            line.note = note_about_values(i);
            return show_rows(i, {shown_words(!work.unknowns.empty() ? "No solution"
                                             : none                 ? "false"
                                                                    : "true")});
        }
        const bool many = solution.outcome == Outcome::Many;
        if (many) {
            work_[i].why_no_solution =
                "The equations above have more than one solution, so Ans has no single value";
        } else if (work.unknowns.size() == 1) {
            work_[i].solution = Complex{solution.unknowns.front().value.constant.value(), 0};
        } else {
            set_solution(i, work.unknowns, {});
        }
        if (!many && says_solutions(i)) return;
        std::vector<ShownValue> rows = system_rows(solution, work.unknowns, line.decimal);
        std::string text;
        for (const ShownValue& shown : rows) text += (text.empty() ? "" : ", ") + shown.text;
        line.joined = rows.size() > 1 ? rows.size() : 0;
        if (many) {
            const std::string words = "Infinitely many solutions";
            rows.insert(rows.begin(), shown_words(words));
            text = rows.size() > 1 ? words + ": " + text : words;
        }
        line.rows = std::move(rows);
        line.result_text = std::move(text);
    }

    // Whether line `i` is nothing but its solution, as x = 2, y = 3 is.
    bool says_solutions(std::size_t i) const {
        std::vector<std::string> names;
        for (const WrittenEquation& equation : work_[i].system) {
            const Expression& left = *equation.left;
            const bool name = left.kind == Kind::Variable || left.kind == Kind::Parameter;
            if (!name || !is_plain_number(*equation.right) ||
                std::ranges::contains(names, left.name)) {
                return false;
            }
            names.push_back(left.name);
        }
        return true;
    }

    // "a is 4 here, because another line says so": what the user may have wanted to be an unknown.
    std::optional<LineNote> note_about_values(std::size_t i) const {
        std::vector<std::string> known;
        for (const std::string& name : uses_of_line(i).variables) {
            const auto value = values_.variables.find(name);
            if (value == values_.variables.end() || is_letter_of(i, name)) continue;
            known.push_back(shown_name(name) + " is " + shown_number(value->second));
        }
        if (known.empty()) return std::nullopt;
        const bool one = known.size() == 1;
        return LineNote{.message = std::format("{} here, because {} so", listed(known),
                                               one ? "another line says" : "other lines say")};
    }

    // What to say to equations that are not only sums of their unknowns times numbers.
    void cannot_solve(std::size_t i, const NotLinear& why, bool complex) {
        if (!why.problem.message.empty()) {
            if (!complex) return set_problem(i, why.problem);
            return wrong(i, "Equations with complex numbers can only be solved one by one yet");
        }
        // In a x + b y = 5, the letters a and b are most likely numbers.
        const auto is_axis = [](const std::string& name) {
            return name == "x" || name == "y" || name == "z";
        };
        std::vector<std::string> letters = work_[i].unknowns;
        const auto rest = std::ranges::remove_if(letters, is_axis);
        const bool has_axis = !rest.empty();
        letters.erase(rest.begin(), rest.end());
        if (has_axis && !letters.empty()) {
            set_problem(i, not_defined(i, letters, true));
            if (std::ranges::none_of(letters, cannot_be_defined)) {
                lines_[i].missing = shown_names(std::move(letters));
            }
            return;
        }
        const bool product = why.part->kind == Kind::Multiply;
        std::string message =
            product ? "Unknowns are multiplied here, so these equations cannot be solved yet"
                    : "Several equations can only be solved yet if each unknown is to the first "
                      "power";
        const auto can_be_drawn = [](const WrittenEquation& equation) {
            return solved_for("y", equation.left, equation.right).has_value();
        };
        if (letters.empty() && std::ranges::all_of(work_[i].system, can_be_drawn)) {
            message += ". On lines of their own, the graph shows where the curves meet";
        }
        wrong(i, std::move(message), why.part->from, why.part->to);
    }

    // Whether x and y are in equation `i`, or two other names without a value.
    bool has_two_unknowns(std::size_t i) const {
        const Uses uses = uses_of_all(expressions_of(i));
        const auto count = std::ranges::count_if(uses.variables, [this](const std::string& name) {
            return !names_.variables.contains(name);
        });
        return count + (uses.parameter ? 1 : 0) > 1;
    }

    // ---- Problems ----

    // `from` and `to` say where in the line it is.
    void wrong(std::size_t i, std::string message, std::size_t from = 0, std::size_t to = 0) {
        set_problem(i, {.message = std::move(message), .from = from, .to = to});
    }
    // The end of the line comes too early.
    void unfinished(std::size_t i, std::string message) {
        set_problem(i, {.message = std::move(message), .unfinished = true, .can_wait = true});
    }

    void set_problem(std::size_t i, Problem problem) {
        lines_[i].kind = problem.unfinished ? LineKind::Unfinished : LineKind::Wrong;
        lines_[i].problem = std::move(problem);
    }

    expr::AngleMode angle_mode_;
    const std::vector<std::size_t>& fitted_itself_;  // the lines that fit y and not ln y
    const std::vector<std::size_t>& all_solutions_;  // those that show complex solutions too
    std::vector<Line> lines_;
    std::vector<Prepared> curves_;
    std::vector<Prepared> integrands_;
    std::vector<Work> work_;
    std::vector<TableWork> tables_;
    std::vector<std::vector<ProperHeading>> headings_;   // of each of them
    std::vector<TableNames> table_names_;                // what a fit has to know about them
    std::vector<std::vector<NamelessColumn>> nameless_;  // of each table, for lists
    std::set<std::string, std::less<>> defined_twice_;   // the letters and curves of two fits
    Names names_;
    Names names_with_y_;  // where y is the name of a number, as in y(x + 1) = 3
    bool uses_angles_ = false;
    std::map<std::string, std::size_t, std::less<>> defined_in_;  // the line of each name
    std::vector<std::size_t> y_lines_;  // those such as y = x^2, which say what y is in y'
    Values values_;
    std::vector<std::size_t> active_;  // lines being calculated right now, each needed by the last
    std::vector<std::size_t> ans_line_;  // for each line with Ans, the line of its value
    std::map<std::string, ExpressionPtr, std::less<>> written_;  // see written_derivative()
};

}  // namespace

Sheet::Sheet(const std::vector<std::string>& texts, expr::AngleMode angle_mode,
             const std::vector<PlacedTable>& tables, const std::vector<std::size_t>& fitted_itself,
             const std::vector<std::size_t>& all_solutions)
    : angle_mode_(angle_mode) {
    Calculation calculation(texts, tables, angle_mode, fitted_itself, all_solutions);
    uses_angles_ = calculation.uses_angles();
    own_names_ = calculation.take_own_names();
    names_ = calculation.take_names();
    lines_ = calculation.take_lines();
    tables_ = calculation.take_tables();
    curves_ = calculation.take_curves();
    integrands_ = calculation.take_integrands();
    y_lines_ = calculation.take_y_lines();
}

const Names& Sheet::names(std::size_t i) const {
    const auto found = own_names_.find(i);
    return found == own_names_.end() ? names_ : found->second;
}

double Sheet::value_at(std::size_t i, double x) const {
    constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();
    if (!lines_[i].has_curve()) return kNoValue;
    return evaluate(curves_[i], angle_mode_, x).value_or(kNoValue);
}

std::vector<Point> Sheet::curve(std::size_t i, double from, double to, std::size_t count,
                                double smallest_jump) const {
    if (!lines_[i].has_curve()) return {};
    if (lines_[i].shape == CurveShape::Dots) return dots(curves_[i], angle_mode_, from, to, count);
    return trace(curves_[i], angle_mode_, from, to, count, smallest_jump);
}

const Prepared* Sheet::slope_of(std::size_t i) const {
    if (!lines_[i].has_curve() && !lines_[i].integral) return nullptr;
    if (slopes_.size() != lines_.size()) slopes_.resize(lines_.size());
    std::optional<Prepared>& slope = slopes_[i];
    if (!slope) {
        slope = prepared_derivative(drawn(i).expression, angle_mode_).value_or(Prepared{});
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
    std::map<std::size_t, SearchedCurve> searched;  // by line
    const auto curve = [&](std::size_t i) -> const SearchedCurve& {
        const auto known = searched.find(i);
        if (known != searched.end()) return known->second;
        return searched.emplace(i, searched_curve(drawn(i), slope_of(i), angle_mode_, search))
            .first->second;
    };
    const auto is_smooth = [this](std::size_t i) { return lines_[i].shape == CurveShape::Line; };
    std::vector<SpecialPoint> found;
    for (const std::size_t i : lines) {
        if (!lines_[i].has_curve() && !lines_[i].integral) continue;
        // The curve of N(0, 1) is there for the area below it, and far out it is 0 to all digits.
        if (!is_smooth(i) || lines_[i].distribution) continue;
        for (SpecialPoint point : special_points(curve(i), angle_mode_, search)) {
            point.line = i;
            found.push_back(point);
        }
    }
    std::vector<std::pair<std::size_t, std::size_t>> pairs;
    for (const std::size_t i : lines) {
        for (const std::size_t j : others) {
            if (i == j || !lines_[i].has_curve() || !lines_[j].has_curve()) continue;
            if (!is_smooth(i) || !is_smooth(j)) continue;
            const auto pair = std::minmax(i, j);
            if (!std::ranges::contains(pairs, pair)) pairs.push_back(pair);
        }
    }
    for (const auto& [i, j] : pairs) {
        for (SpecialPoint point : intersections(curve(i), curve(j), angle_mode_, search)) {
            point.line = i;
            point.other = j;
            found.push_back(point);
        }
    }
    return found;
}

std::optional<Range> Sheet::good_range(std::size_t i, double from, double to) const {
    if (!lines_[i].has_curve()) return std::nullopt;
    if (lines_[i].shape == CurveShape::Dots) {
        const std::vector<Point> all = dots(curves_[i], angle_mode_, from, to, 1000);
        if (all.empty()) return std::nullopt;
        const auto [low, high] = std::ranges::minmax(all, {}, &Point::y);
        return Range{low.y, high.y};
    }
    return sheet::good_range(curves_[i], angle_mode_, from, to);
}

const Prepared& Sheet::drawn(std::size_t i) const {
    return lines_[i].has_curve() ? curves_[i] : integrands_[i];
}

double Sheet::integrand_at(std::size_t i, double x) const {
    constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();
    if (!lines_[i].integral) return kNoValue;
    return evaluate(integrands_[i], angle_mode_, x).value_or(kNoValue);
}

std::vector<Point> Sheet::integrand_curve(std::size_t i, double from, double to, std::size_t count,
                                          double smallest_jump) const {
    if (!lines_[i].integral) return {};
    return trace(integrands_[i], angle_mode_, from, to, count, smallest_jump);
}

}  // namespace calc::sheet

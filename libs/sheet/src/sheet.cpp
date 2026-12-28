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
#include "calc/sheet/reader.hpp"
#include "fit_curve.hpp"
#include "fit_letters.hpp"
#include "fit_line.hpp"
#include "names.hpp"
#include "pairs.hpp"
#include "symbols.hpp"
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

bool has_derivative(const Expression& e) {
    return e.kind == Kind::Derivative ||
           std::ranges::any_of(e.parts,
                               [](const ExpressionPtr& part) { return has_derivative(*part); });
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

// <, ≤, > and ≥, which give the range of an equation, as in x^2 = 2, x > 0.
bool is_comparison(TokenKind kind) {
    return kind == TokenKind::Less || kind == TokenKind::LessEqual || kind == TokenKind::Greater ||
           kind == TokenKind::GreaterEqual;
}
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
// formula of a column y(x) is that curve too, which in a line could also be y times x.
ExpressionPtr with_curve_of_y(const ExpressionPtr& e, const std::string& curve,
                              bool in_column = false) {
    const ExpressionPtr changed =
        with_parts(e, e->parts.size(), [&curve, in_column](const ExpressionPtr& part) {
            return with_curve_of_y(part, curve, in_column);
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
        all.parameter = all.parameter || uses.parameter;
        all.ans = all.ans || uses.ans;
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

// Reads and calculates the lines of a sheet, in three rounds: what each line defines; what it
// calculates, which can only be read when all the names are known; and the results, in the order in
// which the lines need each other. The columns of tables are like lines behind the others.
class Calculation {
  public:
    Calculation(const std::vector<std::string>& texts, const std::vector<PlacedTable>& tables,
                expr::AngleMode angle_mode, const std::vector<std::size_t>& fitted_itself)
        : angle_mode_(angle_mode),
          fitted_itself_(fitted_itself),
          curves_(texts.size()),
          integrands_(texts.size()),
          work_(texts.size()),
          ans_line_(texts.size(), 0) {
        for (const std::string& text : texts) lines_.push_back({.text = text});
        for (std::size_t i = kMaxLines; i < lines_.size(); ++i)
            wrong(i, "There are too many lines");
        const std::size_t count = std::min(lines_.size(), kMaxLines);
        read_left_sides(count, tables);
        find_fits(count, tables);
        find_curves_of_y(count);
        read_headings(tables);
        for (std::size_t i = 0; i < count; ++i) read_right_side(i);
        for (std::size_t i = texts.size(); i < lines_.size(); ++i) read_column(i);
        for (std::size_t i = 0; i < count; ++i) calculate(i);
        for (std::size_t i = texts.size(); i < lines_.size(); ++i) calculate(i);
        for (std::size_t i = 0; i < work_.size() && !uses_angles_; ++i) {
            const Work& work = work_[i];
            uses_angles_ = has_angles(work.tokens, i) || has_angles(work.right_tokens, i) ||
                           has_angles(work.range_tokens, i);
        }
        for (std::size_t i = 0; i < count; ++i) {
            const std::string& parameter = work_[i].parameter;
            lines_[i].parameter = is_nameless_column(parameter) ? "" : parameter;
            if (work_[i].fit) lines_[i].letters = work_[i].fit->letters;
        }
        finish_tables();
        lines_.resize(texts.size());
        curves_.resize(texts.size());
        integrands_.resize(texts.size());
    }

    std::map<std::size_t, Names> take_fit_names() {
        std::map<std::size_t, Names> all;
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            if (work_[i].fit) all.emplace(i, std::move(work_[i].fit->names));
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
    struct Work {
        // What the line calculates: all of it, or what is after the =; for an equation, what is
        // before the =. Empty if there is nothing to calculate, because the line is empty or wrong.
        std::vector<Token> tokens{};
        std::string parameter = "x";  // for an equation, its unknown
        bool starts_with_y = false;   // y = x^2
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

    // Reads what each line defines, but not those that have a `fit`.
    void read_left_sides(std::size_t count, const std::vector<PlacedTable>& tables) {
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
        table_names_.clear();
        for (const PlacedTable& table : tables) table_names_.push_back(names_of_table(table));
    }

    void read_left_side(std::size_t i) {
        Line& line = lines_[i];
        Work& work = work_[i];
        if (line.text.size() > expr::kMaxInputLength) return wrong(i, "This line is too long");
        Tokens read = tokenize(line.text);
        std::vector<Token>& tokens = read.tokens;
        const auto tilde = std::ranges::find(tokens, TokenKind::Tilde, &Token::kind);
        if (tilde != tokens.end()) return wrong_fit(i, {tokens.begin(), tilde});
        const auto equals = std::ranges::find(tokens, TokenKind::Equals, &Token::kind);
        if (equals == tokens.end()) {
            if (read.problem) return set_problem(i, *read.problem);
            if (tokens.size() == 1) return;  // an empty line
            line.kind = LineKind::Number;    // or a curve, if there is an x in it
            work.tokens = std::move(tokens);
            return find_points(i);
        }

        const std::span<const Token> left(tokens.begin(), equals);
        const bool nothing_after = tokens.end() - equals == 2 && !read.problem;
        if (!define(i, left)) {
            if (line.kind == LineKind::Wrong) return;
            if (left.empty()) return wrong(i, "Something is missing before =");
            // f(x, y) = …, but not an equation such as ∫(a x, 0, 1) = 2 or max(x, 1) = 2.
            if (left.size() > 2 && left[0].kind == TokenKind::Word && left[0].text != "int" &&
                left[1].kind == TokenKind::Open && !find_known_name(left[0].text) &&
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
        if (!capital || find_known_name(name.text) || names_.functions.contains(name.text) ||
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
        if (name == "x") return false;  // a vertical line
        if (find_known_name(name)) {
            if (function) return false;  // sin(x) = 1/2
            return wrong_word(
                left[0], std::format("{} already has a meaning, so it cannot be defined", name));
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

    // The headings of a table, beside the names that the lines define.
    std::vector<ProperHeading> headings_of(const TypedTable& typed) const {
        std::vector<NewHeading> headings;
        for (std::size_t c = 0; c < typed.columns().size(); ++c) {
            headings.push_back(
                {.text = typed.columns()[c].heading, .typed = is_typed(typed, c), .is_new = false});
        }
        return proper_headings(headings, names_);
    }
    static bool is_typed(const TypedTable& typed, std::size_t column) {
        return (column == 0 && typed.steps()) || typed.has_cells(column);
    }

    TableNames names_of_table(const PlacedTable& placed) const {
        TableNames table{.line = placed.line};
        for (const ProperHeading& proper : headings_of(*placed.typed)) {
            const std::size_t c = table.columns.size();
            table.columns.push_back({.name = name_inside(proper.heading, c),
                                     .formula = proper.heading.formula,
                                     .typed = is_typed(*placed.typed, c)});
        }
        return table;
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
            if (lines_[i].text.size() > expr::kMaxInputLength) continue;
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
        if (changes) read_left_sides(count, tables);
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
            define(letter);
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

    // What to say to a line with ~ that has no table: `left` is what is before it.
    void wrong_fit(std::size_t i, std::span<const Token> left) {
        if (left.empty()) return wrong(i, "Something is missing before ~");
        if (table_names_.empty()) {
            return wrong(i, "~ fits a formula to a table, and there is no table yet");
        }
        std::string message = "Before ~ goes a column of a table, as in y ~ m x + b";
        if (left.size() == 1 && left[0].kind == TokenKind::Word) {
            message = shown_name(left[0].text) + " is not a column of a table";
        }
        wrong(i, std::move(message), left.front().from, left.back().to);
    }

    // Finds the lines that say what the y of other lines is.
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
            defined_in_.emplace(curve_of_y(i), i);
        }
        names_.y = !y_lines_.empty();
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
            const std::vector<ProperHeading> proper = headings_of(typed);
            for (std::size_t c = 0; c < proper.size(); ++c) {
                const Heading& heading = proper[c].heading;
                Column& column = maker.columns()[c];
                column.heading = proper[c].text;
                column.name = heading.name;
                column.note = heading.note;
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
        return work_[i].calculated ? tables_[*work_[i].table].names : names_;
    }

    // Reads an expression of line `i`.
    std::expected<ExpressionPtr, Problem> read(std::span<const Token> tokens, std::size_t i) const {
        auto expression = read_expression(tokens, names_of(i), work_[i].parameter);
        if (!expression || y_lines_.empty()) return expression;
        return with_curve_of_y(*expression, curve_of_y(y_line_of(i)));
    }

    void read_right_side(std::size_t i) {
        Work& work = work_[i];
        if (work.fit) return read_fit(i);
        if (work.tokens.empty()) return;
        if (work.equation) return read_equation(i);
        if (work.are_points) return read_points(i);
        Line& line = lines_[i];
        if (line.kind == LineKind::Number && goes_on(work.tokens.front().kind)) {
            work.tokens.insert(work.tokens.begin(), {TokenKind::Word, "Ans"});
        }
        const auto expression = read(work.tokens, i);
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
        if (y_lines_.empty()) return;
        work.expression = with_curve_of_y(work.expression, curve_of_y(y_line_of(i)), true);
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
        const bool nothing = !work.expression && work.coordinates.empty() && !work.table;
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
            const bool can_have_hint = lines_[i].problem.message.empty() && !work.fit;
            if (can_have_hint) lines_[i].hint = angle_hint(i);
        }
        active_.pop_back();
        work.state = State::Done;
    }

    // Finds the values of all the names in line `i`. Returns false if one has none; then the line
    // says so.
    bool fill_in(std::size_t i) {
        const Uses uses = uses_of_line(i);
        if (lines_[i].kind == LineKind::Variable && uses.parameter) {
            const std::string& name = lines_[i].name;
            const Token left = tokenize(lines_[i].text).tokens.front();
            set_problem(i, {.message = std::format("For a function, write {}(x) = …", name),
                            .from = left.from,
                            .to = left.to,
                            .instead = name + "(x)"});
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
            if (work_[i].equation && uses.parameter && std::ranges::contains(undefined, "y")) {
                wrong(i, "An equation with both x and y cannot be drawn yet. Write it as y = …");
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
            for (const std::string& called : *names) {
                const std::string name(split_derivative_name(called).function);
                if (is_column(name) || is_letter_of(i, name)) continue;
                if (!defined_twice_.contains(name)) continue;
                const std::string shown = shown_name(name);
                wrong(i, names == &uses.functions
                             ? std::format("{0} has two curves, because two lines fit {0}", shown)
                             : shown + " has two values, because two fits look for it");
                return false;
            }
        }
        const bool in_table = work_[i].calculated || work_[i].fit;
        if (uses.parameter && in_table && !need(i, line_of_column(i, 0))) return false;
        for (const std::string& name : uses.variables) {
            if (is_letter_of(i, name)) continue;
            const std::size_t other = is_column(name)
                                          ? line_of_column(i, columns->find(name)->second)
                                          : defined_in_.find(name)->second;
            // A column without a name is called by its formula.
            if (!need(i, other, is_nameless_column(name) ? lines_[other].text : name)) return false;
        }
        for (const std::string& name : uses.functions) {
            if (is_curve_of_y(name)) lines_[i].y_line = y_line_of(i);
            if (split_derivative_name(name).order > 0) {
                if (!derive(i, name)) return false;
            } else if (!need(i, defined_in_.find(name)->second, name)) {
                return false;
            }
        }
        if (uses.ans && work_[i].table) {
            wrong(i, "Ans is only for lines, not for tables");
            return false;
        }
        return !uses.ans || find_ans(i);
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
    // Whether line `i` is a fit that looks for this letter.
    bool is_letter_of(std::size_t i, std::string_view name) const {
        return work_[i].fit && std::ranges::contains(work_[i].fit->letters, name);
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
        const std::optional<Prepared> found =
            prepared_derivative(values_.functions.find(previous)->second.expression, angle_mode_);
        if (!found) {
            wrong(i, std::format("The derivative of {} takes too long to calculate",
                                 shown_function(function)));
            return false;
        }
        values_.functions.emplace(name, *found);
        return true;
    }

    // An expression of a line, ready to calculate. Its names have their values. An error if that
    // takes too long.
    std::expected<Prepared, std::string> ready(const Expression& expression,
                                               const ColumnPlaces& columns = {}) const {
        Prepared prepared = prepare(expression, values_, columns);
        if (prepared.steps <= kMaxSteps && prepared.depth <= kMaxDepth) {
            const ExpressionPtr derived =
                with_derivatives(prepared.expression, [this](const ExpressionPtr& e) {
                    const std::optional<Prepared> found = prepared_derivative(e, angle_mode_);
                    return found ? found->expression : nullptr;
                });
            if (!derived) return std::unexpected("This derivative takes too long to calculate");
            if (derived != prepared.expression) prepared = measure(derived);
        }
        if (prepared.steps > kMaxSteps || prepared.depth > kMaxDepth) {
            return std::unexpected("This takes too long to calculate");
        }
        return prepared;
    }

    // An expression of a line as a textbook writes it, with 2x for (x^2)'. Null if it is too long.
    ExpressionPtr written(const ExpressionPtr& expression) const {
        return with_derivatives(expression, [this](const ExpressionPtr& e) {
            return derivative(e, angle_mode_).value_or(nullptr);
        });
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
        if (!shown) return;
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
            split.order == 1 ? written(work_[defined_in_.find(split.function)->second].expression)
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
        const bool can_be_curve =
            line.kind == LineKind::Number || line.kind == LineKind::Variable || line.has_curve();
        if (!can_be_curve || work.equation || work.are_points || !work.expression) return "";
        if (work.expression->kind == Kind::Variable) return "";  // only t
        if (uses_of_line(i).parameter) return "";
        std::vector<const Expression*> places;
        const auto find = [&](const auto& self, const Expression& e) -> void {
            if (e.kind == Kind::Variable && e.name == t) places.push_back(&e);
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
            const auto equals = std::ranges::find(tokens, TokenKind::Equals, &Token::kind);
            if (left.empty() || std::ranges::any_of(left, is_column) || equals == tokens.end()) {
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
        } else if (looks_like_power(name)) {
            problem.message = name + " is not defined";
            const Expression* found = nullptr;
            for (const Expression* e : expressions_of(i)) {
                if (found == nullptr) found = find_variable(*e, name);
            }
            if (found != nullptr) {
                problem.from = found->from;
                problem.to = found->to;
                problem.instead = std::format("{}^{}", name[0], name[1]);
            }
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
        if (lines_[i].kind == LineKind::Wrong) return false;  // they need each other
        if (lines_[other].value || curves_[other].expression) return true;
        if (work_[other].fit && lines_[other].problem.message.empty()) {
            if (is_letter_of(other, name)) return true;
            wrong(i, std::format("There is no curve for {}", shown_name(name)));
            return false;
        }
        const bool column = work_[other].table.has_value();
        if (column && lines_[other].problem.message.empty()) return true;
        const std::string shown = shown_function(name);
        if (lines_[other].kind == LineKind::Points) {
            wrong(i, std::format("{} is a point, which has no single value", shown));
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

    // Ans is the result of the nearest line above that calculates a number.
    bool find_ans(std::size_t i) {
        for (std::size_t other = i; other-- > 0;) {
            const LineKind kind = lines_[other].kind;
            if (kind == LineKind::Empty || lines_[other].has_curve() || work_[other].equation ||
                work_[other].are_points || work_[other].fit) {
                continue;
            }
            if (!need(i, other)) return false;
            values_.ans = *lines_[other].value;
            ans_line_[i] = other;
            return true;
        }
        set_problem(i, {.message = "There is no result above to go on from", .unfinished = true});
        return false;
    }

    // Every line from `i` on that is being calculated right now needs the next one, and the last
    // one needs line `i` again.
    void report_circle(std::size_t i) {
        const auto first = std::ranges::find(active_, i);
        std::vector<std::string> names;
        for (auto line = first; line != active_.end(); ++line) {
            const std::string& name = lines_[*line].name;
            names.push_back(!name.empty()                ? name
                            : work_[*line].starts_with_y ? "y"
                            : work_[*line].fit           ? "a fit"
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
        if (work_[i].equation) return solve_equation(i);
        if (work_[i].are_points) return place_points(i);
        if (work_[i].fit) return find_fit(i);
        Line& line = lines_[i];
        const Expression& expression = *work_[i].expression;
        line.decimal = uses_decimal(i);
        auto found = ready(expression);
        if (!found) return wrong(i, found.error());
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
            curves_[i] = std::move(prepared);
            show_derivative(i);
            return;
        }
        const auto value = evaluate(prepared, angle_mode_);
        if (!value) return set_problem(i, why_no_value(prepared, angle_mode_));
        line.value = *value;
        work_[i].angle = angle_of(expression, i);
        if (line.kind == LineKind::Variable) {
            values_.variables[line.name] = *value;
            line.adjustable =
                is_plain_number(expression) &&
                !std::ranges::contains(work_[i].tokens, TokenKind::Degree, &Token::kind);
            const Uses uses = uses_of(expression);
            line.constant =
                uses.variables.empty() && uses.functions.empty() && !uses.ans && !uses.integral;
        }
        if (line.adjustable) return;
        const Formula typed = formula_of(expression);
        ShownValue shown = shown_value(*value, line.decimal, &typed);
        if (work_[i].angle == Angle::Inverse && *value != 0) add_degrees(shown, *value);
        line.result = std::move(shown.formula);
        line.result_text = std::move(shown.text);
        line.copies = std::move(shown.copies);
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
        if (!left || !right) return wrong(i, !left ? left.error() : right.error());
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
        if (!answer.problem.message.empty()) return set_problem(i, answer.problem);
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
        ShownValue shown = shown_value(value, true);
        shown.formula = row({name_formula(letter), sign("="), std::move(shown.formula)});
        shown.text = std::format("{} = {}", letter, shown.text);
        return shown;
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
            if (column.calculated) formulas[c] = column.expression;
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
        const auto numbers = [&](const ExpressionPtr& e, int digits) {
            return with_numbers(e, values_, maker.places(), angle_mode_, digits);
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
            known.push_back(std::format("{} = {}", shown_name(name),
                                        shown_number(values_.variables.find(name)->second)));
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
        if (!found) return wrong(i, found.error());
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
                return line.has_curve() && to_text(*work_[i].expression) == text;
            });
        }
        const DerivativeName split = split_derivative_name(e.name);
        const std::size_t function = defined_in_.find(split.function)->second;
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
        if (!prepared) return std::unexpected(Problem{.message = prepared.error()});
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
            if (kind == TokenKind::Open) ++depth;
            if (kind == TokenKind::Close) --depth;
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
        return is_in(expressions_of(i), i, has_decimal,
                     [this](std::size_t other) { return lines_[other].decimal; });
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
        return uses.ans && is_in_line(ans_line_[i]);
    }

    // The expressions of line `i`: what it calculates; for a fit, its sides; for an equation too,
    // with the ends of its range; for points, their coordinates.
    std::vector<const Expression*> expressions_of(std::size_t i) const {
        const Work& work = work_[i];
        if (work.fit && work.fit->right) return {work.fit->left.get(), work.fit->right.get()};
        std::vector<const Expression*> expressions;
        if (work.expression) expressions.push_back(work.expression.get());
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

    // Whether an angle of line `i`, which has a result, was most likely meant in degrees where
    // angles are in radians, or the other way around: then the user should know.
    std::optional<AngleHint> angle_hint(std::size_t i) const {
        const Work& work = work_[i];
        std::vector<OddAngle> odd;
        for (const std::vector<Token>* tokens : {&work.tokens, &work.right_tokens}) {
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
        AngleHint hint = hint_about(odd, lines_[i].text, angle_mode_);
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
            !std::ranges::all_of(uses.functions, has_value)) {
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
            case Kind::Variable:
                return work_[defined_in_.find(e.name)->second].angle;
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
            if (tokens[k].kind == TokenKind::Open) ++depth;
            if (tokens[k].kind == TokenKind::Close) --depth;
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
            if (const auto problem = number_with_comma(tokens, comma)) {  // x^2 = 1,000
                work.tokens.clear();                                      // nothing to calculate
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
            if (token.kind == TokenKind::Open) ++depth;
            if (token.kind == TokenKind::Close) --depth;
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
        const auto empty = std::ranges::find_if(pieces, &std::vector<Token>::empty);
        if (empty != pieces.end()) {  // 0 ≤ x ≤ is not finished
            const auto k = static_cast<std::size_t>(empty - pieces.begin());
            unfinished(i, signs.empty() ? range_expected
                                        : std::format("Something is missing {} {}",
                                                      k == 0 ? "before" : "after",
                                                      comparison_sign(signs[k == 0 ? 0 : k - 1])));
            return false;
        }
        if (signs.empty() || signs.size() > 2) {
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

    // The solutions of equation `i`, whose names have their values now; or for an equation
    // without an unknown, whether it is true.
    void solve_equation(std::size_t i) {
        Line& line = lines_[i];
        const Work& work = work_[i];
        line.decimal = uses_decimal(i);
        auto left = ready(*work.expression);
        if (!left) return wrong(i, left.error());
        auto right = ready(*work.right);
        if (!right) return wrong(i, right.error());
        if (left->steps + right->steps >= kMaxSteps ||
            std::max(left->depth, right->depth) >= kMaxDepth) {
            return wrong(i, "This takes too long to calculate");
        }
        std::optional<LineIntegral> none;
        for (Prepared* side : {&*left, &*right}) {
            const auto computed = with_integrals(side->expression, none);
            if (!computed) return set_problem(i, computed.error());
            *side = measure(*computed);
            if (const auto problem = why_never_a_value(*side, angle_mode_)) {
                return set_problem(i, *problem);
            }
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
        const Solutions solved = solve(*left, *right, angle_mode_, range);
        if (solved.outcome == Solutions::Outcome::TooMany) {
            return set_problem(i, {.message = too_many(line.unknown, range), .unfinished = true});
        }
        if (solved.outcome == Solutions::Outcome::Along) {
            return wrong(i, std::format("Some solutions are all the numbers along a piece of the "
                                        "{} axis, which cannot be shown yet",
                                        line.unknown));
        }
        line.solutions = solved.list;
        line.wave = is_wave(*left->expression) || is_wave(*right->expression);
        // x = 2 says its solution itself.
        if (work.expression->kind == Kind::Parameter && is_plain_number(*work.right) &&
            !work.range_formula) {
            return;
        }
        show_rows(i, solution_rows(solved, line.unknown, line.decimal));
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
    std::vector<Line> lines_;
    std::vector<Prepared> curves_;
    std::vector<Prepared> integrands_;
    std::vector<Work> work_;
    std::vector<TableWork> tables_;
    std::vector<TableNames> table_names_;               // what a fit has to know about each of them
    std::set<std::string, std::less<>> defined_twice_;  // the letters and curves of two fits
    Names names_;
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
             const std::vector<PlacedTable>& tables, const std::vector<std::size_t>& fitted_itself)
    : angle_mode_(angle_mode) {
    Calculation calculation(texts, tables, angle_mode, fitted_itself);
    uses_angles_ = calculation.uses_angles();
    fit_names_ = calculation.take_fit_names();
    names_ = calculation.take_names();
    lines_ = calculation.take_lines();
    tables_ = calculation.take_tables();
    curves_ = calculation.take_curves();
    integrands_ = calculation.take_integrands();
    y_lines_ = calculation.take_y_lines();
}

const Names& Sheet::names(std::size_t i) const {
    const auto found = fit_names_.find(i);
    return found == fit_names_.end() ? names_ : found->second;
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
    std::vector<SpecialPoint> found;
    for (const std::size_t i : lines) {
        if (!lines_[i].has_curve() && !lines_[i].integral) continue;
        for (SpecialPoint point : special_points(curve(i), angle_mode_, search)) {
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

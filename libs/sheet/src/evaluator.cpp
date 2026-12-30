#include "calc/sheet/evaluator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/arithmetic.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/exact.hpp"
#include "calc/sheet/special.hpp"
#include "names.hpp"
#include "root_exponent.hpp"

namespace calc::sheet {
namespace {

using expr::Builtin;
using expr::ErrorKind;
using expr::Result;

expr::NodeKind operator_kind(Kind kind) {
    switch (kind) {
        case Kind::Add:
            return expr::NodeKind::Add;
        case Kind::Subtract:
            return expr::NodeKind::Subtract;
        case Kind::Multiply:
            return expr::NodeKind::Multiply;
        case Kind::Divide:
            return expr::NodeKind::Divide;
        default:
            return expr::NodeKind::Power;
    }
}

class Evaluator {
  public:
    explicit Evaluator(expr::AngleMode angle_mode, std::span<const double> row = {})
        : angle_mode_(angle_mode), row_(row) {}

    Result<double> value_of(const Expression& e, double parameter) {
        switch (e.kind) {
            case Kind::Number:
            case Kind::Constant:
            case Kind::Ans:
            case Kind::Variable:
                return e.value;
            case Kind::Parameter:
                return parameter == 0 ? 0.0 : parameter;  // never -0
            case Kind::Column:
                return row_[static_cast<std::size_t>(e.value)];
            case Kind::Negate: {
                const Result<double> value = value_of(*e.parts[0], parameter);
                if (!value) return value;
                return *value == 0 ? 0.0 : -*value;
            }
            case Kind::Builtin:
                return call_builtin(e, parameter);
            case Kind::Call:
                return call_function(e, parameter);
            case Kind::Power:
                return power(e, parameter);
            case Kind::Special:
                return call_special(e, parameter);
            case Kind::Derivative:  // the sheet calculates them first, but there is none of x!
                if (e.parts[0]->kind == Kind::Special) {
                    return expr::fail(ErrorKind::Domain, why_no_derivative(*e.parts[0]), {});
                }
                [[fallthrough]];
            case Kind::Integral:
            case Kind::List:  // without_lists() calculates these first
            case Kind::Dots:
            case Kind::Index:
            case Kind::NamedList:
                return expr::fail(ErrorKind::Domain, "This cannot be calculated here yet", {});
            default: {
                const Result<double> left = value_of(*e.parts[0], parameter);
                if (!left) return left;
                const Result<double> right = value_of(*e.parts[1], parameter);
                if (!right) return right;
                Result<double> result =
                    expr::apply_operator(operator_kind(e.kind), *left, *right, {}, {});
                if (!result) note(e, *left, *right);
                return result;
            }
        }
    }

    // Where the last error was. A curve can have thousands of them, so this is quick, and the
    // message is only made when somebody wants to read it: in why_no_value().
    struct Failure {
        const Expression* operation = nullptr;  // the one without a value
        // of a root such as x^(3/2): x and 2
        std::array<double, kMostSpecialParts> operands{};
        // If that is in a function of the sheet: the innermost call around it, and the x of its
        // function; and the outermost call, which is in the line itself.
        const Expression* function = nullptr;
        double x = 0;
        const Expression* call = nullptr;
    };
    const Failure& failure() const { return failure_; }

  private:
    void note(const Expression& operation, double left, double right = 0) {
        failure_.operation = &operation;
        failure_.operands = {left, right};
    }

    // base^exponent, which is a root if the exponent is written as a fraction (root_exponent.hpp).
    Result<double> power(const Expression& e, double parameter) {
        const Result<double> base = value_of(*e.parts[0], parameter);
        if (!base) return base;

        const Expression& written = *e.parts[1];
        const Expression* const quotient = written_quotient(written);
        if (quotient == nullptr) {
            const Result<double> exponent = value_of(written, parameter);
            if (!exponent) return exponent;
            return real_power(e, *base, *exponent);
        }
        Result<double> above = value_of(*quotient->parts[0], parameter);
        if (!above) return above;
        if (quotient != &written) above = -*above;
        const Result<double> below = value_of(*quotient->parts[1], parameter);
        if (!below) return below;
        if (const auto fraction = root_exponent(*above, *below)) {
            Result<double> result = root_power(*base, *fraction);
            if (!result) note(e, *base, fraction->below);
            return result;
        }
        const Result<double> exponent =
            expr::apply_operator(expr::NodeKind::Divide, *above, *below, {}, {});
        if (!exponent) {
            note(*quotient, *above, *below);
            return exponent;
        }
        return real_power(e, *base, *exponent);
    }

    // For the power `e`.
    Result<double> real_power(const Expression& e, double base, double exponent) {
        Result<double> result = expr::apply_operator(expr::NodeKind::Power, base, exponent, {}, {});
        if (!result) note(e, base, exponent);
        return result;
    }

    Result<double> root_power(double base, RootExponent exponent) const {
        const expr::ArgumentValue arguments[] = {{base, {}}, {exponent.below, {}}};
        const Result<double> root = expr::apply_builtin(Builtin::Root, arguments, {}, angle_mode_);
        if (!root) return root;
        return expr::apply_operator(expr::NodeKind::Power, *root, exponent.above, {}, {});
    }

    Result<double> call_builtin(const Expression& call, double parameter) {
        // sin(810°) and sin(-810°) in radians: in degrees they have no rounding errors, as
        // 810·π/180 has.
        const Expression& first = *call.parts[0];
        const bool negative = first.kind == Kind::Negate;
        const Expression* const angle = degrees_of(negative ? *first.parts[0] : first);
        if (angle != nullptr && takes_angle(call.builtin->id)) {
            const Result<double> value = value_of(*angle, parameter);
            if (!value) return value;
            const expr::ArgumentValue argument[] = {{negative ? -*value : *value, {}}};
            Result<double> result =
                expr::apply_builtin(call.builtin->id, argument, {}, expr::AngleMode::Degrees);
            if (!result) note(call, argument[0].value);
            return result;
        }
        expr::ArgumentValue arguments[2];  // no built-in function takes more
        for (std::size_t i = 0; i < call.parts.size(); ++i) {
            const Result<double> value = value_of(*call.parts[i], parameter);
            if (!value) return value;
            arguments[i].value = *value;
        }
        Result<double> result =
            expr::apply_builtin(call.builtin->id, {arguments, call.parts.size()}, {}, angle_mode_);
        if (!result) note(call, arguments[0].value, arguments[1].value);
        return result;
    }

    // 5! or P(85 < X < 115)
    Result<double> call_special(const Expression& call, double parameter) {
        std::array<double, kMostSpecialParts> values{};
        for (std::size_t i = 0; i < call.parts.size(); ++i) {
            const Result<double> value = value_of(*call.parts[i], parameter);
            if (!value) return value;
            values[i] = *value;
        }
        const auto result = special_value(call, {values.data(), call.parts.size()});
        if (result) return *result == 0 ? 0.0 : *result;  // never -0
        failure_.operation = &call;
        failure_.operands = values;
        return expr::fail(ErrorKind::Domain, "", {});
    }

    static bool takes_angle(Builtin id) {
        return id == Builtin::Sin || id == Builtin::Cos || id == Builtin::Tan;
    }

    // f(2): the expression of f, with 2 for its x.
    Result<double> call_function(const Expression& call, double parameter) {
        const Result<double> argument = value_of(*call.parts[0], parameter);
        if (!argument) return argument;
        Result<double> value = value_of(*call.parts[1], *argument);
        if (!value) {
            if (failure_.function == nullptr) {
                failure_.function = &call;
                failure_.x = *argument;
            }
            failure_.call = &call;
        }
        return value;
    }

    expr::AngleMode angle_mode_;
    std::span<const double> row_;
    Failure failure_;
};

// ---- Messages ----

// What input_text() gives, with the signs that the line shows: "2π r − 3" for "2pi r - 3". Its
// spaces do not break, so that it stays on one row.
std::string with_real_signs(std::string_view text) {
    const auto is_in_word = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    std::string result;
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t start = i;
        while (i < text.size() && is_in_word(text[i])) ++i;
        if (i > start) {
            const std::string_view word = text.substr(start, i - start);
            result += word == "pi" ? "π" : shown_name(word);
            continue;
        }
        const char c = text[i++];
        if (c == '-') {
            result += "−";
        } else if (c == '*') {
            result += "·";
        } else if (c == ' ') {
            result += "\u00A0";
        } else {
            result += c;
        }
    }
    return result;
}

// ", but 2 − 5 is −3", or "" if the part is just a number: the line shows that itself. Nor is a
// long part repeated, or one with a number that was calculated, which has no digits of its own.
std::string part_is(std::string_view before, const Expression& part, double value) {
    constexpr std::size_t kLongest = 30;
    const Expression& number = part.kind == Kind::Negate ? *part.parts[0] : part;
    if (number.kind == Kind::Number || number.kind == Kind::Constant) return "";
    const auto is_calculated = [](const auto& self, const Expression& e) -> bool {
        if (e.kind == Kind::Number && e.name.empty()) return true;
        return std::ranges::any_of(
            e.parts, [&self](const ExpressionPtr& inner) { return self(self, *inner); });
    };
    if (is_calculated(is_calculated, part)) return "";
    const std::string text = input_text(part);
    if (text.size() > kLongest) return "";
    return std::format("{}{} is {}", before, with_real_signs(text), shown_number(value));
}

// What is wrong with the operation that has no value, and which part of it is.
struct Reason {
    std::string message{};
    const Expression* part = nullptr;
};

Reason reason_of_special(const Expression& e, std::span<const double> operands) {
    const SpecialReason reason = why_no_special_value(e, operands.first(e.parts.size()));
    if (reason.part >= e.parts.size()) return {reason.message, &e};
    const Expression& part = *e.parts[reason.part];
    std::string message = reason.message + part_is(", but ", part, operands[reason.part]);
    // The numbers of a distribution are in the line of its X.
    if (reason.part >= own_parts(e)) return {shown_name(e.name) + ": " + message, &e};
    return {std::move(message), &part};
}

Reason reason_of(const Evaluator::Failure& failure, ErrorKind kind, expr::AngleMode angle_mode) {
    const Expression& e = *failure.operation;
    if (e.kind == Kind::Special) return reason_of_special(e, failure.operands);
    const double left = failure.operands[0];
    const double right = failure.operands[1];
    if (kind == ErrorKind::Overflow) {
        return {"This is too large. Numbers go up to about 1.8·10^308", &e};
    }
    const Expression& first = *e.parts[0];
    if (e.kind == Kind::Divide) {
        const Expression& divisor = *e.parts[1];
        return {"Division by zero" + part_is(", because ", divisor, right), &divisor};
    }
    if (e.kind == Kind::Power && left == 0) {
        return {"0 to a negative power is a division by zero" + part_is(", and ", first, left), &e};
    }
    if (e.kind == Kind::Power) {
        const bool root = std::trunc(right) == right;
        return {(root ? "An even root of a negative number is not a real number"
                      : "A negative number to this power is not a real number") +
                    part_is(", and ", first, left),
                &e};
    }
    const std::string_view name = e.builtin->name;
    switch (e.builtin->id) {
        case Builtin::Sqrt:
            return {"A negative number has no real square root" + part_is(", and ", first, left),
                    &first};
        case Builtin::Root:
            if (kind == ErrorKind::Argument) {
                return {
                    "The second value of root has to be a whole number from 1, as in root(8, 3)" +
                        part_is(", but ", *e.parts[1], right),
                    e.parts[1].get()};
            }
            return {"An even root of a negative number is not a real number" +
                        part_is(", and ", first, left),
                    &first};
        case Builtin::Tan: {
            const Expression& angle = first.kind == Kind::Negate ? *first.parts[0] : first;
            const bool degrees =
                angle_mode == expr::AngleMode::Degrees || degrees_of(angle) != nullptr;
            return {"tan has no value at " + shown_number(left) + (degrees ? "°" : ""), &first};
        }
        case Builtin::Asin:
        case Builtin::Acos:
            return {std::format("{} needs a number from −1 to 1{}", name,
                                part_is(", but ", first, left)),
                    &first};
        default:  // ln and log
            return {std::format("{} needs a number greater than 0{}", name,
                                part_is(", but ", first, left)),
                    &first};
    }
}

// A part of an expression, and the calls of functions around it: the innermost one, and the
// outermost one, which is in the line itself.
struct Part {
    const Expression* expression = nullptr;
    const Expression* function = nullptr;
    const Expression* call = nullptr;
    ExpressionPtr kept{};  // `expression`, if it is not a part of a longer-lived one
};

// Why the part has no value. Empty if it has one.
Problem problem_of(const Part& part, expr::AngleMode angle_mode, double parameter,
                   std::span<const double> row = {}) {
    Evaluator evaluator(angle_mode, row);
    const Result<double> value = evaluator.value_of(*part.expression, parameter);
    if (value) return {};
    const Evaluator::Failure& failure = evaluator.failure();
    if (failure.operation == nullptr) return {.message = value.error().message};
    Reason reason = reason_of(failure, value.error().kind, angle_mode);
    // What is wrong in a function is in another line. Here it is the call that has no value.
    if (failure.function != nullptr) {
        reason.message = std::format("{}({}): {}", shown_function(failure.function->name),
                                     shown_number(failure.x), reason.message);
        reason.part = failure.call;
    } else if (part.function != nullptr) {
        reason.message =
            std::format("{}(x): {}", shown_function(part.function->name), reason.message);
    }
    if (part.call != nullptr) reason.part = part.call;
    return {.message = std::move(reason.message), .from = reason.part->from, .to = reason.part->to};
}

// Whether the value of the part changes with x. Adds the parts of it that do not to `constants`,
// each as large as it can be.
bool changes_with_x(const Part& part, std::vector<Part>& constants) {
    const Expression& e = *part.expression;
    if (e.kind == Kind::Parameter || e.kind == Kind::Column) return true;
    if (e.kind == Kind::Call) {  // f(x), and the expression of f, with an x of its own
        if (!changes_with_x({e.parts[0].get(), part.function, part.call}, constants)) return false;
        const Part inside{e.parts[1].get(), &e, part.call == nullptr ? &e : part.call};
        if (!changes_with_x(inside, constants)) constants.push_back(inside);
        return true;
    }
    std::vector<Part> unchanged;
    for (const ExpressionPtr& inner : e.parts) {
        const Part inside{inner.get(), part.function, part.call};
        if (!changes_with_x(inside, constants)) unchanged.push_back(inside);
    }
    if (unchanged.size() == e.parts.size()) return false;
    constants.insert(constants.end(), unchanged.begin(), unchanged.end());
    // x/0 and root(x, 1.5) have no value for any x because of their second part alone, just as 1/0
    // and root(1, 1.5).
    const bool second_decides =
        e.kind == Kind::Divide || (e.kind == Kind::Builtin && e.builtin->id == Builtin::Root);
    // So has nCr(x, 2.5), and P(X < x) if the standard deviation of X is -1.
    if ((second_decides && !unchanged.empty() &&
         unchanged.back().expression == e.parts.back().get()) ||
        (e.kind == Kind::Special && !unchanged.empty())) {
        Expression of_one = e;
        for (std::size_t i = 0; i < e.parts.size(); ++i) {
            const auto is_same = [&](const Part& other) {
                return other.expression == e.parts[i].get();
            };
            if (std::ranges::any_of(unchanged, is_same)) continue;
            const Expression one =
                e.kind == Kind::Special ? good_number(e, i) : Expression{.value = 1, .name = "1"};
            of_one.parts[i] = std::make_shared<const Expression>(one);
        }
        Part whole{.function = part.function, .call = part.call};
        whole.kept = std::make_shared<const Expression>(std::move(of_one));
        whole.expression = whole.kept.get();
        constants.push_back(std::move(whole));
    }
    return true;
}

}  // namespace

Prepared prepare(const Expression& expression, const Values& values, const ColumnPlaces& columns) {
    Expression filled_in = expression;
    Prepared prepared{.steps = 1};
    const auto fill_in_list = [&](std::string_view name) {
        if (!values.lists.contains(name)) return false;
        filled_in.kind = Kind::NamedList;
        filled_in.value = -1;
        filled_in.name = name;
        return true;
    };
    if (expression.kind == Kind::Ans && !fill_in_list(kAns)) filled_in.value = values.ans;
    if (expression.kind == Kind::Variable) {
        const auto column = columns.find(expression.name);
        if (column != columns.end()) {
            filled_in.kind = Kind::Column;
            filled_in.value = static_cast<double>(column->second);
        } else if (!fill_in_list(expression.name)) {
            filled_in.value = values.variables.find(expression.name)->second;
        }
    }
    const auto count = [&prepared](const Prepared& part) {
        prepared.steps += part.steps;
        prepared.depth = std::max(prepared.depth, part.depth);
    };
    for (ExpressionPtr& part : filled_in.parts) {
        const Prepared prepared_part = prepare(*part, values, columns);
        count(prepared_part);
        part = prepared_part.expression;
    }
    if (expression.kind == Kind::Call) {
        const Prepared& function = values.functions.find(expression.name)->second;
        count(function);
        filled_in.parts.push_back(function.expression);
    }
    if (expression.kind == Kind::Special && !expression.name.empty()) {
        const RandomVariable& x = values.randoms.find(expression.name)->second;
        filled_in.distribution = x.kind;
        for (const Prepared& number : x.numbers) {
            count(number);
            filled_in.parts.push_back(number.expression);
        }
    }
    ++prepared.depth;
    prepared.expression = std::make_shared<const Expression>(std::move(filled_in));
    return prepared;
}

namespace {

// A part that the expression has twice is calculated twice, so its steps count twice; but each
// part is measured once, so that this is quick however often parts are shared.
Prepared measure(const ExpressionPtr& expression, std::map<const Expression*, Prepared>& measured) {
    constexpr std::size_t kCountedSteps = std::numeric_limits<std::size_t>::max() / 4;
    const auto found = measured.find(expression.get());
    if (found != measured.end()) return found->second;
    Prepared result{.expression = expression, .steps = 1};
    for (const ExpressionPtr& part : expression->parts) {
        const Prepared inner = measure(part, measured);
        result.steps = std::min(result.steps + inner.steps, kCountedSteps);  // never overflows
        result.depth = std::max(result.depth, inner.depth);
    }
    ++result.depth;
    measured.emplace(expression.get(), result);
    return result;
}

}  // namespace

Prepared measure(const ExpressionPtr& expression) {
    std::map<const Expression*, Prepared> measured;
    return measure(expression, measured);
}

std::optional<double> evaluate(const Prepared& prepared, expr::AngleMode angle_mode,
                               double parameter, std::span<const double> row) {
    const Result<double> value =
        Evaluator(angle_mode, row).value_of(*prepared.expression, parameter);
    if (!value) return std::nullopt;
    return *value;
}

Problem why_no_value(const Prepared& prepared, expr::AngleMode angle_mode, double parameter,
                     std::span<const double> row) {
    return problem_of({prepared.expression.get()}, angle_mode, parameter, row);
}

std::optional<Problem> why_never_a_value(const Prepared& prepared, expr::AngleMode angle_mode) {
    std::vector<Part> constants;
    const Part all{prepared.expression.get()};
    if (!changes_with_x(all, constants)) constants.push_back(all);
    for (const Part& part : constants) {
        if (!Evaluator(angle_mode).value_of(*part.expression, 0)) {
            return problem_of(part, angle_mode, 0);
        }
    }
    return std::nullopt;
}

bool is_too_large(const Prepared& prepared, expr::AngleMode angle_mode, double parameter) {
    const Result<double> value = Evaluator(angle_mode).value_of(*prepared.expression, parameter);
    return !value && value.error().kind == ErrorKind::Overflow;
}

}  // namespace calc::sheet

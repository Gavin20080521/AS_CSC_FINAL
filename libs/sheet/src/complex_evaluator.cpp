#include "complex_evaluator.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

#include "calc/expr/arithmetic.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/special.hpp"
#include "root_exponent.hpp"

namespace calc::sheet {
namespace {

using expr::AngleMode;
using expr::Builtin;
using expr::ErrorKind;
using Value = std::optional<RoundedComplex>;

bool takes_angle(Builtin id) {
    return id == Builtin::Sin || id == Builtin::Cos || id == Builtin::Tan;
}
bool is_whole(double value) { return std::trunc(value) == value; }

// The function of any complex number, where it has a value.
RoundedComplex function_of(Builtin id, const RoundedComplex& z, AngleMode mode) {
    switch (id) {
        case Builtin::Sqrt:
            return square_root(z);
        case Builtin::Cbrt:
            return root(z, 3);
        case Builtin::Abs:
            return modulus(z);
        case Builtin::Exp:
            return exponential(z);
        case Builtin::Ln:
            return logarithm(z);
        case Builtin::Log:
            return logarithm(z) / rounded(std::numbers::ln10);
        case Builtin::Sin:
            return sine(z, mode);
        case Builtin::Cos:
            return cosine(z, mode);
        case Builtin::Tan:
            return tangent(z, mode);
        case Builtin::Asin:
            return arcsine(z, mode);
        case Builtin::Acos:
            return arccosine(z, mode);
        default:
            return arctangent(z, mode);
    }
}

class ComplexEvaluator {
  public:
    ComplexEvaluator(AngleMode angle_mode, std::span<const double> row)
        : angle_mode_(angle_mode), row_(row) {}

    // This is recursive, so each case has a function of its own: they need much more of the stack.
    Value value_of(const Expression& e, const RoundedComplex& x) {
        switch (e.kind) {
            case Kind::Number:
            case Kind::Constant:
            case Kind::Ans:
            case Kind::Variable:
                return rounded(e.value);
            case Kind::Complex:
                return rounded(Complex{e.value, e.imaginary});
            case Kind::Parameter:
                return x;
            case Kind::Column:
                return number_in_row(e, row_).transform(
                    [](double number) { return rounded(number); });
            case Kind::Negate:
                return value_of(*e.parts[0], x).transform([](const RoundedComplex& z) {
                    return -z;
                });
            case Kind::Add:
            case Kind::Subtract:
            case Kind::Multiply:
            case Kind::Divide:
                return combined(e, x);
            case Kind::Power:
                return power(e, x);
            case Kind::Builtin:
                return call_builtin(e, x);
            case Kind::Call:
                return call_function(e, x);
            case Kind::Special:
                return call_special(e, x);
            default:  // what the sheet calculates first
                return std::nullopt;
        }
    }

    const Failure& failure() const { return failure_; }
    const NegativeNumber& negative() const { return negative_; }

  private:
    Value fail(const Expression& operation, ErrorKind kind, double left, double right = 0) {
        failure_.set(operation, kind, left, right);
        return std::nullopt;
    }
    // Where a number has to be real, but the value of `part` is not
    Value fail_not_real(const Expression& part, const RoundedComplex& value) {
        failure_.not_real = &part;
        failure_.value = value.value;
        return std::nullopt;
    }
    Value finite(const Expression& operation, const RoundedComplex& z) {
        if (std::isfinite(z.value.re) && std::isfinite(z.value.im)) return z;
        return fail(operation, ErrorKind::Overflow, 0);
    }

    // Its square root, or another even one, is not real.
    void note_negative(const Expression& part, const RoundedComplex& z) {
        if (negative_.part != nullptr) return;
        negative_ = {.part = &part, .value = z.value.re, .function = function_, .x = x_};
    }

    Value combined(const Expression& e, const RoundedComplex& x) {
        const Value left = value_of(*e.parts[0], x);
        if (!left) return left;
        const Value right = value_of(*e.parts[1], x);
        if (!right) return right;
        switch (e.kind) {
            case Kind::Add:
                return finite(e, *left + *right);
            case Kind::Subtract:
                return finite(e, *left - *right);
            case Kind::Multiply:
                return finite(e, *left * *right);
            default:
                if (right->is_zero()) return fail(e, ErrorKind::DivideByZero, left->value.re);
                return finite(e, *left / *right);
        }
    }

    // base^exponent, which is a root if the exponent is written as a fraction (root_exponent.hpp).
    Value power(const Expression& e, const RoundedComplex& x) {
        const Value base = value_of(*e.parts[0], x);
        if (!base) return base;
        const Expression& written = *e.parts[1];
        const Expression* const quotient = written_quotient(written);
        if (quotient == nullptr) {
            const Value exponent = value_of(written, x);
            return exponent ? raised(e, *base, *exponent) : exponent;
        }
        Value above = value_of(*quotient->parts[0], x);
        if (!above) return above;
        if (quotient != &written) above = -*above;
        const Value below = value_of(*quotient->parts[1], x);
        if (!below) return below;
        if (above->is_real() && below->is_real()) {
            const auto fraction = root_exponent(above->value.re, below->value.re);
            if (fraction) return root_power(e, *base, *fraction);
        }
        if (below->is_zero()) return fail(*quotient, ErrorKind::DivideByZero, above->value.re);
        return raised(e, *base, *above / *below);
    }

    Value root_power(const Expression& e, const RoundedComplex& base, RootExponent exponent) {
        const auto [above, below] = exponent;
        if (base.is_real() && (base.value.re >= 0 || std::fmod(below, 2) != 0)) {
            const expr::ArgumentValue arguments[] = {{base.value.re, {}}, {below, {}}};
            const auto root_value = expr::apply_builtin(Builtin::Root, arguments, {}, angle_mode_);
            const auto value =
                root_value ? expr::apply_operator(expr::NodeKind::Power, *root_value, above, {}, {})
                           : root_value;
            if (!value) return fail(e, value.error().kind, base.value.re, below);
            const RoundedComplex size = base.value.re < 0 ? -base : base;
            return with_real_value(*value, whole_power(root(size, below), above));
        }
        if (base.is_real()) note_negative(*e.parts[0], base);
        return finite(e, whole_power(root(base, below), above));
    }

    Value raised(const Expression& e, const RoundedComplex& base, const RoundedComplex& exponent) {
        const double n = exponent.value.re;
        if (base.is_real() && exponent.is_real()) {
            const double b = base.value.re;
            if (b < 0 && !is_whole(n) && is_whole(2 * n)) {  // (-4)^0.5
                note_negative(*e.parts[0], base);
                return finite(e, whole_power(square_root(base), 2 * n));
            }
            const auto value = expr::apply_operator(expr::NodeKind::Power, b, n, {}, {});
            if (!value) return fail(e, value.error().kind, b, n);
            return real_power(*value, base, exponent);
        }
        if (base.is_zero()) {
            if (n > 0) return RoundedComplex{};
            failure_.complex = !exponent.is_real();
            return fail(e, ErrorKind::DivideByZero, 0, n);
        }
        if (exponent.is_real() && std::fabs(n) <= kMostWholePower / 2) {
            if (is_whole(n)) return finite(e, whole_power(base, n));
            if (is_whole(2 * n)) return finite(e, whole_power(square_root(base), 2 * n));
        }
        const Expression& first = *e.parts[0];
        if (first.kind == Kind::Constant && first.builtin->id == Builtin::E) {
            return finite(e, exponential(exponent));
        }
        return finite(e, exponential(exponent * logarithm(base)));
    }

    // For the functions of real numbers, which are the same as without an i in the line.
    Value call_builtin(const Expression& call, const RoundedComplex& x) {
        const Builtin id = call.builtin->id;
        const Expression* argument = call.parts[0].get();
        const bool negative = argument->kind == Kind::Negate;
        AngleMode mode = angle_mode_;
        // sin(810°) in radians: in degrees it has no rounding errors, as 810·π/180 has.
        const Expression* const angle = degrees_of(negative ? *argument->parts[0] : *argument);
        const bool in_degrees = angle != nullptr && takes_angle(id);
        if (in_degrees) {
            argument = angle;
            mode = AngleMode::Degrees;
        }
        Value z = value_of(*argument, x);
        if (!z) return z;
        if (in_degrees && negative) z = -*z;
        if (id == Builtin::Root) return call_root(call, *z, x);
        if (!z->is_real()) {
            if (id == Builtin::Atan && z->value.re == 0 && std::fabs(z->value.im) == 1) {
                return fail(call, ErrorKind::Domain, 0);
            }
            return finite(call, function_of(id, *z, mode));
        }
        if (id == Builtin::Sqrt && z->value.re < 0) {
            note_negative(*argument, *z);
            return square_root(*z);
        }
        const expr::ArgumentValue arguments[] = {{z->value.re, {}}};
        const auto value = expr::apply_builtin(id, arguments, {}, mode);
        if (!value) return fail(call, value.error().kind, z->value.re);
        return with_real_value(*value, function_of(id, *z, mode));
    }

    // root(z, n)
    Value call_root(const Expression& call, const RoundedComplex& z, const RoundedComplex& x) {
        const Value degree = value_of(*call.parts[1], x);
        if (!degree) return degree;
        if (!degree->is_real()) return fail_not_real(*call.parts[1], *degree);
        const double n = degree->value.re;
        if (n < 1 || !is_whole(n)) return fail(call, ErrorKind::Argument, z.value.re, n);
        if (z.is_real() && (z.value.re >= 0 || std::fmod(n, 2) != 0)) {
            const expr::ArgumentValue arguments[] = {{z.value.re, {}}, {n, {}}};
            const auto value = expr::apply_builtin(Builtin::Root, arguments, {}, angle_mode_);
            if (!value) return fail(call, value.error().kind, z.value.re, n);
            return with_real_value(*value, root(z.value.re < 0 ? -z : z, n));
        }
        if (z.is_real()) note_negative(*call.parts[0], z);
        return root(z, n);
    }

    // 5!, P(85 < X < 115) or |z|
    Value call_special(const Expression& call, const RoundedComplex& x) {
        const SpecialId id = call.special->id;
        if (takes_complex(id)) return call_of_complex(call, x);
        std::array<double, kMostSpecialParts> values{};
        if (has_special_value(call)) {
            for (std::size_t i = 0; i < call.parts.size(); ++i) {
                const Value value = value_of(*call.parts[i], x);
                if (!value) return value;
                if (!value->is_real()) return fail_not_real(*call.parts[i], *value);
                values[i] = value->value.re;
            }
            const auto value = special_value(call, {values.data(), call.parts.size()}, angle_mode_);
            if (value) return rounded(*value);
        }
        failure_.set(call, ErrorKind::Domain, 0);
        failure_.operands = values;
        return std::nullopt;
    }

    Value call_of_complex(const Expression& call, const RoundedComplex& x) {
        const Value z = value_of(*call.parts[0], x);
        if (!z) return z;
        const auto only = [](double part, double error) {
            return RoundedComplex{{part, 0}, {error, 0}};
        };
        switch (call.special->id) {
            case SpecialId::Angle:
                if (z->is_zero()) return fail(call, ErrorKind::Domain, 0);
                return argument(*z, angle_mode_);
            case SpecialId::Conjugate:
                return conjugate(*z);
            case SpecialId::RealPart:
                return only(z->value.re, z->error.re);
            default:
                return only(z->value.im, z->error.im);
        }
    }

    // f(2i): the expression of f, with 2i for its x.
    Value call_function(const Expression& call, const RoundedComplex& x) {
        const Value argument = value_of(*call.parts[0], x);
        if (!argument) return argument;
        const Expression* const function = function_;
        const Complex outer_x = x_;
        function_ = &call;
        x_ = argument->value;
        const Value value = value_of(*call.parts[1], *argument);
        function_ = function;
        x_ = outer_x;
        if (!value) failure_.leave(call, argument->value);
        return value;
    }

    AngleMode angle_mode_;
    std::span<const double> row_;
    Failure failure_;
    NegativeNumber negative_;
    // The call that is calculated now, and the x of its function
    const Expression* function_ = nullptr;
    Complex x_{};
};

struct Contents {
    bool complex = false;  // a number that is not real
    bool changes = false;  // x or a column of a table
};
Contents contents_of(const Expression& e) {
    if (e.kind == Kind::Call && e.parts.size() == 2) {
        // f(w): the x in the expression of f is w.
        const Contents argument = contents_of(*e.parts[0]);
        return {argument.complex || contents_of(*e.parts[1]).complex, argument.changes};
    }
    Contents contents{.complex = e.kind == Kind::Complex,
                      .changes = e.kind == Kind::Parameter || e.kind == Kind::Column};
    for (const ExpressionPtr& part : e.parts) {
        const Contents inner = contents_of(*part);
        contents.complex = contents.complex || inner.complex;
        contents.changes = contents.changes || inner.changes;
    }
    return contents;
}

}  // namespace

ExpressionPtr with_real_constants(const ExpressionPtr& expression, AngleMode angle_mode) {
    // The smallest parts, so that P(X < |w|) is P(X < 5), and still a P( ).
    const ExpressionPtr changed = with_parts(
        expression, expression->parts.size(),
        [angle_mode](const ExpressionPtr& part) { return with_real_constants(part, angle_mode); });
    const Contents contents = contents_of(*changed);
    if (!contents.complex || contents.changes) return changed;
    const auto value = calculate_complex(*changed, angle_mode).value;
    if (!value || !value->is_real()) return changed;
    return std::make_shared<const Expression>(
        Expression{.from = expression->from, .to = expression->to, .value = value->value.re});
}

ComplexOutcome calculate_complex(const Expression& expression, AngleMode angle_mode,
                                 const Complex& parameter, std::span<const double> row) {
    ComplexEvaluator evaluator(angle_mode, row);
    ComplexOutcome outcome{.value = evaluator.value_of(expression, rounded(parameter))};
    outcome.failure = evaluator.failure();
    outcome.negative = evaluator.negative();
    return outcome;
}

}  // namespace calc::sheet

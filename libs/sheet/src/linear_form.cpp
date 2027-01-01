#include "linear_form.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "calc/sheet/evaluator.hpp"
#include "simplify.hpp"

namespace calc::sheet {
namespace {

using Found = std::expected<LinearForm, NotLinear>;

// This is recursive, so each case has a function of its own: they need much more of the stack.
class FormFinder {
  public:
    FormFinder(std::size_t unknowns, expr::AngleMode angle_mode, std::optional<std::size_t> x)
        : unknowns_(unknowns), angle_mode_(angle_mode) {
        if (x) x_ = unknown(*x);
    }

    Found form(const ExpressionPtr& e) {
        switch (e->kind) {
            case Kind::Number:
                return number(*e);
            case Kind::Column:
                return unknown(static_cast<std::size_t>(e->value));
            case Kind::Parameter:
                return *parameter_;
            case Kind::Negate:
                return negative(e);
            case Kind::Add:
            case Kind::Subtract:
                return sum(e);
            case Kind::Multiply:
                return product(e);
            case Kind::Divide:
                return quotient(e);
            case Kind::Power:
                return whole_power(e);
            case Kind::Call:
                return call(e);
            default:
                return other(e);
        }
    }

  private:
    static LinearForm constant(Quantity value) { return {.constant = std::move(value)}; }

    static Found number(const Expression& e) {
        const auto typed = exact(e);
        return constant(typed ? Quantity::fraction(typed->above, typed->below)
                              : Quantity::of(e.value));
    }

    LinearForm unknown(std::size_t k) const {
        LinearForm form{.factors = std::vector<Quantity>(unknowns_)};
        form.factors[k] = Quantity(1);
        return form;
    }

    // Each part of `a`, changed by the number.
    template <class Change>
    static LinearForm each(LinearForm a, Change change) {
        a.constant = change(a.constant);
        for (Quantity& factor : a.factors) factor = change(factor);
        return without_zeros(std::move(a));
    }
    static LinearForm without_zeros(LinearForm a) {
        if (std::ranges::all_of(a.factors, &Quantity::is_zero)) a.factors.clear();
        return a;
    }

    Found negative(const ExpressionPtr& e) {
        Found inside = form(e->parts[0]);
        if (!inside) return inside;
        return each(std::move(*inside), [](const Quantity& a) { return -a; });
    }

    Found sum(const ExpressionPtr& e) {
        Found left = form(e->parts[0]);
        if (!left) return left;
        Found right = form(e->parts[1]);
        if (!right) return right;
        const bool minus = e->kind == Kind::Subtract;
        const auto total = [minus](const Quantity& a, const Quantity& b) {
            return minus ? a - b : a + b;
        };
        left->constant = total(left->constant, right->constant);
        if (right->is_constant()) return left;
        left->factors.resize(unknowns_);
        for (std::size_t k = 0; k < unknowns_; ++k) {
            left->factors[k] = total(left->factors[k], right->factors[k]);
        }
        return without_zeros(std::move(*left));
    }

    Found product(const ExpressionPtr& e) {
        Found left = form(e->parts[0]);
        if (!left) return left;
        Found right = form(e->parts[1]);
        if (!right) return right;
        if (!left->is_constant()) std::swap(left, right);
        if (!left->is_constant()) return not_linear(e);
        return each(std::move(*right), [&left](const Quantity& a) { return left->constant * a; });
    }

    Found quotient(const ExpressionPtr& e) {
        Found below = form(e->parts[1]);
        if (!below) return below;
        if (!below->is_constant()) return not_linear(e);
        Found above = form(e->parts[0]);
        if (!above) return above;
        if (below->constant.is_zero()) return without_value(e);
        return each(std::move(*above), [&below](const Quantity& a) { return a / below->constant; });
    }

    // 2^3 and 0.1^2 are exact; and x^1 is x.
    Found whole_power(const ExpressionPtr& e) {
        constexpr double kMostExponent = 64;
        const Found exponent = form(e->parts[1]);
        if (!exponent) return exponent;
        Found base = form(e->parts[0]);
        if (!base) return base;
        if (!exponent->is_constant()) return not_linear(e);
        const Quantity& n = exponent->constant;
        if (n.is_one()) return base;
        if (!base->is_constant()) return not_linear(e);
        const bool whole = n.is_exact() && std::trunc(n.value()) == n.value();
        const Quantity& a = base->constant;
        if (!whole || std::fabs(n.value()) > kMostExponent || a.is_zero() || !a.is_exact()) {
            return other(e);
        }
        const Quantity result = power(a, static_cast<std::uint64_t>(std::fabs(n.value())));
        return constant(n.value() < 0 ? Quantity(1) / result : result);
    }

    // f(u): the expression of f, with the form of u for its x.
    Found call(const ExpressionPtr& e) {
        const Found argument = form(e->parts[0]);
        if (!argument) return argument;
        const LinearForm* const outside = std::exchange(parameter_, &*argument);
        Found value = form(e->parts[1]);
        parameter_ = outside;
        if (value) return value;
        Problem& problem = value.error().problem;
        if (problem.message.empty()) return not_linear(e);
        if (argument->is_constant()) return without_value(e);  // "f(2): Division by zero"
        // What is wrong in f is in another line. Here it is the call that has no value.
        problem.from = e->from;
        problem.to = e->to;
        return value;
    }

    // A function, or something else that has only a value if there is no unknown in it.
    Found other(const ExpressionPtr& e) {
        if (has_unknown(*e)) return not_linear(e);
        const Prepared prepared = measure(e);
        const auto value = evaluate(prepared, angle_mode_, value_of_parameter());
        if (!value) return without_value(e);
        return constant(Quantity::of(*value));
    }

    bool has_unknown(const Expression& e) const {
        if (e.kind == Kind::Column) return true;
        if (e.kind == Kind::Parameter) return !parameter_->is_constant();
        // The parameter inside another function is its own, and so is that of an integral.
        const std::size_t first = e.kind == Kind::Integral ? 1 : 0;
        const std::size_t end = e.kind == Kind::Call ? 1 : e.parts.size();
        for (std::size_t k = first; k < end; ++k) {
            if (has_unknown(*e.parts[k])) return true;
        }
        return false;
    }

    double value_of_parameter() const { return parameter_->constant.value(); }

    std::unexpected<NotLinear> not_linear(const ExpressionPtr& e) const {
        return std::unexpected(NotLinear{.part = e.get()});
    }
    std::unexpected<NotLinear> without_value(const ExpressionPtr& e) const {
        // Whatever the unknowns are, it has no value.
        const std::vector<double> any(unknowns_, 1.0);
        Problem problem = why_no_value(measure(e), angle_mode_, value_of_parameter(), any);
        if (problem.message.empty()) {  // it has one, but only because of rounding
            problem = {
                .message = "This cannot be calculated accurately", .from = e->from, .to = e->to};
        }
        return std::unexpected(NotLinear{.problem = std::move(problem)});
    }

    std::size_t unknowns_;
    expr::AngleMode angle_mode_;
    LinearForm x_{};                     // the parameter of the expression
    const LinearForm* parameter_ = &x_;  // that of the function that is looked at now
};

}  // namespace

std::expected<LinearForm, NotLinear> linear_form(const ExpressionPtr& prepared,
                                                 std::size_t unknowns, expr::AngleMode angle_mode,
                                                 std::optional<std::size_t> x) {
    return FormFinder(unknowns, angle_mode, x).form(prepared);
}

}  // namespace calc::sheet

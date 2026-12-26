#pragma once

// Only for the files of this library.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "calc/expr/wide.hpp"
#include "calc/stats/model.hpp"
#include "wide_functions.hpp"

namespace calc::stats {

// A set of unknown numbers: bit k is for the unknown k.
using Unknowns = std::uint32_t;
constexpr Unknowns only(std::size_t k) { return Unknowns{1} << k; }
constexpr bool contains(Unknowns set, std::size_t k) { return (set & only(k)) != 0; }
constexpr Unknowns all_of(std::size_t count) {  // at most 32
    return count == 0 ? 0 : ~Unknowns{0} >> (32 - count);
}

// Calculates a model for all samples at once, and its derivatives by the unknown numbers.
template <class Real>
class Evaluation {
  public:
    using Column = std::vector<Real>;  // a number for each sample
    using Use = Functions<Real>;

    // `inputs` has a column for each input.
    Evaluation(const Model& model, std::span<const std::vector<double>> inputs, std::size_t count)
        : steps_(model.steps()),
          count_(count),
          results_(steps_.size()),
          uses_(steps_.size(), 0),
          has_input_(steps_.size(), false) {
        for (std::size_t i = 0; i < steps_.size(); ++i) {
            const Step& step = steps_[i];
            results_[i].by.resize(model.unknowns());
            if (step.operation == Operation::Unknown) uses_[i] = only(step.first);
            if (has_operands(step.operation)) uses_[i] = uses_[step.first];
            if (has_two_operands(step.operation)) uses_[i] |= uses_[step.second];
            has_input_[i] = step.operation == Operation::Input ||
                            (has_operands(step.operation) && has_input_[step.first]) ||
                            (has_two_operands(step.operation) && has_input_[step.second]);
            // What has no unknown number in it is always the same.
            if (step.operation == Operation::Input) {
                for (const double a : inputs[step.first]) results_[i].of.push_back(Real{a});
            } else if (uses_[i] == 0) {
                calculate_step(i);
            }
        }
    }

    // With these values of the unknown numbers, and the derivatives by the numbers in `wanted`.
    void calculate(std::span<const Real> unknowns, Unknowns wanted) {
        unknowns_ = unknowns;
        wanted_ = wanted;
        for (std::size_t i = 0; i < steps_.size(); ++i) {
            if (uses_[i] != 0) calculate_step(i);
        }
    }

    // How far rounding can have moved the value for each sample, in units of the precision of a
    // Real: every step rounds its result, and hands on what the steps before it did. In
    // a (1 - e^(-x/b)) with a very large b, 1 less nearly 1 leaves only a few digits.
    std::vector<double> rounding() {
        errors_.assign(steps_.size(), {});
        rounds_ = true;
        for (std::size_t i = 0; i < steps_.size(); ++i) calculate_step(i);
        rounds_ = false;
        std::vector<double>& last = errors_.back();
        // assign() must not get a number of the column that it changes.
        if (last.size() != count_) last = std::vector<double>(count_, last.front());
        return std::move(last);
    }

    // Which unknown numbers a step uses
    Unknowns uses(std::size_t step) const { return uses_[step]; }

    // The results for one step, which the last one is if nothing else is said.
    Column values() const { return values(steps_.size() - 1); }
    Column values(std::size_t step) const { return for_all(results_[step].of); }
    Column derivative(std::size_t unknown) const { return derivative(steps_.size() - 1, unknown); }
    Column derivative(std::size_t step, std::size_t unknown) const {
        if (!contains(uses_[step] & wanted_, unknown)) return Column(count_, Real{});
        return for_all(results_[step].by[unknown]);
    }

  private:
    struct Result {
        Column of;               // only one number if it is the same for all samples
        std::vector<Column> by;  // the derivative by each unknown number
    };

    Column for_all(const Column& column) const {
        return column.size() == count_ ? column : Column(count_, column.front());
    }

    // An operand: its number for sample k.
    struct Operand {
        const Real* first;
        std::size_t next;
        const Real& operator[](std::size_t k) const { return first[k * next]; }
    };
    static Operand operand(const Column& column) {
        return {column.data(), column.size() == 1 ? std::size_t{0} : std::size_t{1}};
    }

    // The error of the result of step i, if its operands have `errors` and the result changes by
    // `slope(k)` for each of them.
    template <class Slope>
    void add_errors(std::size_t i, const std::vector<double>& errors, Slope slope) {
        for (std::size_t k = 0; k < errors_[i].size(); ++k) {
            const double error = errors[errors.size() == 1 ? 0 : k];
            if (error > 0) errors_[i][k] += std::fabs(high_of(slope(k))) * error;
        }
    }

    // `value(a)`, and the slope of it by a, `slope(a, value)`.
    template <class Value, class Slope>
    void one(std::size_t i, Value value, Slope slope) {
        const Result& from = results_[steps_[i].first];
        Column& of = results_[i].of;
        if (rounds_) {
            const Operand a = operand(from.of);
            for (const Real& result : of) errors_[i].push_back(std::fabs(high_of(result)));
            add_errors(i, errors_[steps_[i].first],
                       [&](std::size_t k) { return slope(a[k], of[k]); });
            return;
        }
        of.resize(from.of.size());
        const Operand a = operand(from.of);
        for (std::size_t k = 0; k < of.size(); ++k) of[k] = value(a[k]);
        const Unknowns by = uses_[i] & wanted_;
        if (by == 0) return;
        slopes_.resize(of.size());
        for (std::size_t k = 0; k < of.size(); ++k) slopes_[k] = slope(a[k], of[k]);
        for_each(by, [&](std::size_t u) {
            Column& result = results_[i].by[u];
            result.resize(of.size());
            const Operand inner = operand(from.by[u]);
            for (std::size_t k = 0; k < of.size(); ++k) result[k] = slopes_[k] * inner[k];
        });
    }

    // `value(a, b)`, and the slopes by a and by b.
    template <class Value, class First, class Second>
    void two(std::size_t i, Value value, First first, Second second) {
        const Step& step = steps_[i];
        const Result& left = results_[step.first];
        const Result& right = results_[step.second];
        Column& of = results_[i].of;
        const Operand a = operand(left.of);
        const Operand b = operand(right.of);
        if (rounds_) {
            for (const Real& result : of) errors_[i].push_back(std::fabs(high_of(result)));
            add_errors(i, errors_[step.first],
                       [&](std::size_t k) { return first(a[k], b[k], of[k]); });
            add_errors(i, errors_[step.second],
                       [&](std::size_t k) { return second(a[k], b[k], of[k]); });
            return;
        }
        of.resize(std::max(left.of.size(), right.of.size()));
        for (std::size_t k = 0; k < of.size(); ++k) of[k] = value(a[k], b[k]);
        const Unknowns by = uses_[i] & wanted_;
        for_each(by, [&](std::size_t u) { results_[i].by[u].assign(of.size(), Real{}); });
        const auto add = [&](const Result& from, Unknowns uses, auto slope) {
            if ((uses & by) == 0) return;
            slopes_.resize(of.size());
            for (std::size_t k = 0; k < of.size(); ++k) slopes_[k] = slope(a[k], b[k], of[k]);
            for_each(uses & by, [&](std::size_t u) {
                Column& result = results_[i].by[u];
                const Operand inner = operand(from.by[u]);
                for (std::size_t k = 0; k < of.size(); ++k) {
                    result[k] = result[k] + slopes_[k] * inner[k];
                }
            });
        };
        add(left, uses_[step.first], first);
        add(right, uses_[step.second], second);
    }

    template <class Do>
    static void for_each(Unknowns set, Do apply) {
        for (; set != 0; set &= set - 1) apply(static_cast<std::size_t>(std::countr_zero(set)));
    }

    void calculate_step(std::size_t i) {
        const Step& step = steps_[i];
        if (rounds_ && !has_operands(step.operation)) {
            errors_[i] = {0};
            return;
        }
        constexpr auto kOne = [](auto...) { return Real{1}; };
        constexpr auto kLess = [](auto...) { return Real{-1}; };
        switch (step.operation) {
            case Operation::Number:
                results_[i].of = {Real{step.value}};
                return;
            case Operation::Input:
                return;
            case Operation::Unknown:
                results_[i].of = {unknowns_[step.first]};
                results_[i].by[step.first] = {Real{1}};
                return;
            case Operation::Negate:
                return one(i, [](Real a) { return -a; }, kLess);
            case Operation::Add:
                return two(i, [](Real a, Real b) { return a + b; }, kOne, kOne);
            case Operation::Subtract:
                return two(i, [](Real a, Real b) { return a - b; }, kOne, kLess);
            case Operation::Multiply:
                return two(
                    i, [](Real a, Real b) { return a * b; }, [](Real, Real b, Real) { return b; },
                    [](Real a, Real, Real) { return a; });
            case Operation::Divide:
                return two(
                    i, [](Real a, Real b) { return a / b; },
                    [](Real, Real b, Real) { return Real{1} / b; },
                    [](Real, Real b, Real value) { return -value / b; });
            case Operation::Power:
                return two(
                    i,
                    // (-2)^x only has values for whole x, and (-2)^n for a whole n: that is no
                    // curve, and nothing to look for.
                    [varies = has_input_[step.second] || uses_[step.second] != 0](Real a, Real b) {
                        return varies && high_of(a) < 0 ? Real{NAN} : Use::power(a, b);
                    },
                    [](Real a, Real b, Real) {
                        return high_of(b) == 0 ? Real{} : b * Use::power(a, b - Real{1});
                    },
                    [](Real a, Real, Real value) {
                        return high_of(a) > 0 ? value * Use::logarithm(a) : Real{};
                    });
            case Operation::OddPower:
                return two(
                    i,
                    [](Real a, Real b) {
                        return high_of(a) < 0 ? -Use::power(-a, b) : Use::power(a, b);
                    },
                    [](Real a, Real b, Real value) { return b * value / a; },
                    [](auto...) { return Real{}; });  // it is a Number
            case Operation::Exp:
                return one(
                    i, [](Real a) { return Use::exponential(a); },
                    [](Real, Real value) { return value; });
            case Operation::Ln:
                return one(
                    i, [](Real a) { return Use::logarithm(a); },
                    [](Real a, Real) { return Real{1} / a; });
            case Operation::Sqrt:
                return one(
                    i, [](Real a) { return Use::square_root(a); },
                    [](Real, Real value) { return Real{0.5} / value; });
            case Operation::Sin:
                return one(
                    i, [](Real a) { return Use::sine_cosine(a).sine; },
                    [](Real a, Real) { return Use::sine_cosine(a).cosine; });
            case Operation::Cos:
                return one(
                    i, [](Real a) { return Use::sine_cosine(a).cosine; },
                    [](Real a, Real) { return -Use::sine_cosine(a).sine; });
            case Operation::Tan:
                return one(
                    i,
                    [](Real a) {
                        const auto [sine, cosine] = Use::sine_cosine(a);
                        return sine / cosine;
                    },
                    [](Real, Real value) { return Real{1} + value * value; });
            case Operation::Asin:
                return one(
                    i, [](Real a) { return Use::arcsine(a); },
                    [](Real a, Real) {
                        return Real{1} / Use::square_root((Real{1} - a) * (Real{1} + a));
                    });
            case Operation::Acos:
                return one(
                    i, [](Real a) { return Use::kQuarterTurn - Use::arcsine(a); },
                    [](Real a, Real) {
                        return Real{-1} / Use::square_root((Real{1} - a) * (Real{1} + a));
                    });
            case Operation::Atan:
                return one(
                    i, [](Real a) { return Use::arctangent(a); },
                    [](Real a, Real) { return Real{1} / (Real{1} + a * a); });
            case Operation::Abs:
                return one(
                    i, [](Real a) { return high_of(a) < 0 ? -a : a; },
                    [](Real a, Real) { return Real{high_of(a) < 0 ? -1.0 : 1.0}; });
        }
    }

    std::vector<Step> steps_;
    std::size_t count_;  // of samples
    std::vector<Result> results_;
    std::vector<Unknowns> uses_;   // of each step
    std::vector<bool> has_input_;  // whether it is not the same for all samples
    std::span<const Real> unknowns_;
    Unknowns wanted_ = 0;
    Column slopes_;
    bool rounds_ = false;                      // calculate_step() finds the errors, see rounding()
    std::vector<std::vector<double>> errors_;  // of the results
};

}  // namespace calc::stats

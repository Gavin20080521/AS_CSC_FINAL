#include "equation_system.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "calc/expr/display.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/expression.hpp"
#include "calc/sheet/formula.hpp"
#include "elimination.hpp"
#include "quantity.hpp"

namespace calc::sheet {

SystemSolution solve_system(std::span<const LinearForm> equations, std::size_t unknowns) {
    using Outcome = SystemSolution::Outcome;
    Grid grid(equations.size(), unknowns + 1);
    for (std::size_t row = 0; row < equations.size(); ++row) {
        const LinearForm& equation = equations[row];
        for (std::size_t k = 0; k < equation.factors.size(); ++k) {
            grid.at(row, k) = equation.factors[k];
        }
        grid.at(row, unknowns) = -equation.constant;
    }
    const Reduced found = reduced(std::move(grid), unknowns);
    const std::size_t rank = found.pivots.size();
    if (!found.is_certain) return {.outcome = Outcome::NotAccurate};
    for (std::size_t row = rank; row < equations.size(); ++row) {
        if (!found.grid.at(row, unknowns).is_zero()) return {.outcome = Outcome::None};
    }
    SystemSolution solution{.outcome = rank == unknowns ? Outcome::One : Outcome::Many};
    std::vector<Quantity> numbers;
    for (std::size_t row = 0; row < rank; ++row) {
        SystemSolution::Unknown unknown{.index = found.pivots[row]};
        unknown.value.constant = found.grid.at(row, unknowns);
        numbers.push_back(unknown.value.constant);
        if (rank < unknowns) {
            unknown.value.factors.resize(unknowns);
            for (std::size_t k = unknown.index + 1; k < unknowns; ++k) {
                unknown.value.factors[k] = -found.grid.at(row, k);
                numbers.push_back(unknown.value.factors[k]);
            }
        }
        solution.unknowns.push_back(std::move(unknown));
    }
    if (!are_accurate(numbers)) return {.outcome = Outcome::NotAccurate};
    return solution;
}

namespace {

ExpressionPtr made(Expression expression) {
    return std::make_shared<const Expression>(std::move(expression));
}

ExpressionPtr number(double value) {
    return made({.value = value, .name = expr::format_for_display(value)});
}

// |a|, or |a| times the name if there is one: "3z/2", or "1.5z" with `decimal`
ExpressionPtr term(const Quantity& a, const std::string& name, bool decimal) {
    const auto fraction = decimal ? std::nullopt : a.shown_fraction();
    const double above = std::fabs(fraction ? static_cast<double>(fraction->whole) : a.value());
    ExpressionPtr result = number(above);
    if (!name.empty()) {
        const ExpressionPtr variable = made({.kind = Kind::Variable, .name = name});
        result =
            above == 1 ? variable : made({.kind = Kind::Multiply, .parts = {result, variable}});
    }
    if (!fraction || fraction->below == 1) return result;
    return made(
        {.kind = Kind::Divide, .parts = {result, number(static_cast<double>(fraction->below))}});
}

// 2 - 3z/2 + t. It starts with a number or an unknown that has no minus, if there is one.
ExpressionPtr written(const LinearForm& form, std::span<const std::string> names, bool decimal) {
    struct Term {
        ExpressionPtr size;
        bool minus;
    };
    std::vector<Term> terms;
    const auto add = [&](const Quantity& a, const std::string& name) {
        if (!a.is_zero()) terms.push_back({term(a, name, decimal), a.value() < 0});
    };
    add(form.constant, "");
    for (std::size_t k = 0; k < form.factors.size(); ++k) add(form.factors[k], names[k]);
    if (terms.empty()) return number(0);
    const auto plus = std::ranges::find(terms, false, &Term::minus);
    if (plus != terms.end()) std::rotate(terms.begin(), plus, plus + 1);
    ExpressionPtr sum = terms[0].size;
    if (terms[0].minus) sum = made({.kind = Kind::Negate, .parts = {sum}});
    for (const Term& next : std::span(terms).subspan(1)) {
        sum = made({.kind = next.minus ? Kind::Subtract : Kind::Add,
                    .parts = {std::move(sum), next.size}});
    }
    return sum;
}

}  // namespace

std::vector<ShownValue> system_rows(const SystemSolution& solution,
                                    std::span<const std::string> names, bool decimal) {
    std::vector<ShownValue> rows;
    for (const auto& [index, value] : solution.unknowns) {
        ShownValue shown;
        if (value.is_constant()) {
            const auto fraction = value.constant.shown_fraction();
            const bool only_decimal = decimal || (value.constant.is_exact() && !fraction);
            shown = shown_value(value.constant.value(), only_decimal, nullptr, fraction);
        } else {
            const ExpressionPtr expression = written(value, names, decimal);
            shown.formula = formula_of(*expression);
            shown.text = input_text(*expression);
            shown.copies = {shown.text};
        }
        rows.push_back(with_name(names[index], std::move(shown)));
    }
    return rows;
}

}  // namespace calc::sheet

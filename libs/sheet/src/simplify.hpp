#pragma once

// Makes expressions as simply as a textbook writes them: 3x^2 - a, and not x^2·3 + 0 - a.
// Derivatives (derivative.cpp) are made with it, and the y of an equation such as 2x + y = 5
// (solved_for.cpp). Only for the code of calc_sheet.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "calc/expr/builtins.hpp"
#include "calc/sheet/expression.hpp"
#include "rational.hpp"

namespace calc::sheet {

// ---- Looking at expressions ----

// The exact value of a number, such as 2.5, -3 or 1/3. Nothing for other expressions.
std::optional<rational::Rational> exact(const Expression& e);
bool is_zero(const Expression& e);

// Whether the expression changes with its parameter. A call of a function f(u) changes only if u
// does: the parameter inside f is f's own.
bool depends(const Expression& e);

// Whether the two are the same, part by part.
bool equal(const Expression& a, const Expression& b);

bool is_e(const Expression& e);

// ---- Making them ----

class Simplifier {
  public:
    explicit Simplifier(std::size_t max_parts) : parts_left_(max_parts) {}

    // Whether it has made more than `max_parts` parts. Then what it has made is of no use.
    bool too_large() const { return too_large_; }

    ExpressionPtr make(Expression expression);
    ExpressionPtr make(Kind kind, std::vector<ExpressionPtr> parts);
    ExpressionPtr call(expr::Builtin id, std::vector<ExpressionPtr> arguments);
    ExpressionPtr pi();
    ExpressionPtr integer(std::int64_t value);
    ExpressionPtr number(const rational::Rational& r);

    ExpressionPtr add(const ExpressionPtr& a, const ExpressionPtr& b);
    ExpressionPtr sub(const ExpressionPtr& a, const ExpressionPtr& b);
    ExpressionPtr neg(const ExpressionPtr& a);
    // Numbers first, then what does not change with x: 2x, a cos(ax). x·x^2 is x^3, and a number
    // times a fraction goes above its line.
    ExpressionPtr mul(const ExpressionPtr& a, const ExpressionPtr& b);
    ExpressionPtr div(const ExpressionPtr& a, const ExpressionPtr& b);
    ExpressionPtr pow(const ExpressionPtr& a, const ExpressionPtr& b);

  private:
    struct Term {
        rational::Rational coefficient;
        ExpressionPtr rest;  // nullptr for a number alone
    };

    ExpressionPtr written(std::string digits, double value);
    ExpressionPtr sum(const ExpressionPtr& a, const ExpressionPtr& b, bool subtract);
    std::optional<ExpressionPtr> reduce(const ExpressionPtr& a, const ExpressionPtr& b);
    static std::pair<rational::Rational, ExpressionPtr> coefficient(const ExpressionPtr& e);
    ExpressionPtr times_rest(std::int64_t factor, const ExpressionPtr& rest);
    std::optional<ExpressionPtr> same_base(const ExpressionPtr& a, const ExpressionPtr& b);
    static void add_terms(const ExpressionPtr& e, bool minus, std::vector<Term>& terms);
    std::optional<ExpressionPtr> collect(const std::vector<Term>& terms);
    ExpressionPtr term_expression(const Term& term);

    std::size_t parts_left_;
    bool too_large_ = false;
};

}  // namespace calc::sheet

#pragma once

#include <cstddef>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/expression.hpp"
#include "calc/sheet/problem.hpp"

namespace calc::sheet {

// Lists of numbers, such as [3, 5, 8], and what they have in common, such as their mean
// (docs/07-mac-app.md, section 3, step 23). An expression with a list is calculated once for each
// of its numbers: 2L + 1 is [7, 11, 17] for that list.

// The most numbers of a list: as many as a table has rows.
inline constexpr std::size_t kMaxListLength = 10000;

// What the value of an expression is, as far as its parts tell that before it is calculated: a list
// for [3, 5, 8] and 2L, but a number for mean(L) and L[2], and a matrix for [2, 1; 1, -1]
// (matrices.hpp). If it is not prepared, `values` says what the names are.
enum class ValueKind { Number, List, Matrix };
ValueKind value_kind(const Expression& expression, const Values* values = nullptr);
bool is_list(const Expression& expression, const Values* values = nullptr);

// Whether there is something in a prepared expression that without_lists() has to calculate.
bool has_lists(const Expression& prepared);

// dot(u, v) as sum(u v), and norm(u) as √(sum(u^2)), which is calculated in the same way.
ExpressionPtr with_sum(const Expression& dot_or_norm);

// The expression with a product for each a[b + c] where a is no list and no matrix, as in
// 2 · a · (b + c).
ExpressionPtr with_products(const ExpressionPtr& e, const Values& values);

// What is left of an expression when its lists were calculated.
struct WithoutLists {
    // The same with a number in the place of each mean(L) and L[2]. A list with x in it, as in the
    // curve of sum((L - x)^2), is written out: (3 - x)^2 + (5 - x)^2 + (8 - x)^2. Null if the value
    // is a list itself.
    ExpressionPtr expression{};
    // The numbers of that list. Null if they change with x, as those of L x do.
    ListPtr list{};
    std::string name{};  // of a list in the expression, for a message: "L", or "" if none has one
};

// `prepared` can have integrals, but no derivatives. `with_integrals` puts the values of integrals
// in their place.
using WithIntegrals =
    std::function<std::expected<ExpressionPtr, Problem>(const ExpressionPtr& prepared)>;
std::expected<WithoutLists, Problem> without_lists(const ExpressionPtr& prepared,
                                                   const Values& values, expr::AngleMode angle_mode,
                                                   const WithIntegrals& with_integrals);

// What stats(L), histogram(L, 5) and boxplot(L, f) are about.
struct ListData {
    std::vector<double> numbers{};
    std::vector<double> counts{};        // how often each of them is there, or nothing
    std::optional<double> width{};       // the 5 of histogram(L, 5)
    std::string name{};                  // of the list: "L", or "" if it has none
    std::optional<std::size_t> table{};  // if all of them are columns of this table
    // How much their sum can have changed because they are rounded. If it is not larger than that,
    // it is 0, as that of v - mean(v).
    double rounding = 0;
};
// `prepared` is a function that is all of a line.
std::expected<ListData, Problem> data_of(const Expression& prepared, const Values& values,
                                         expr::AngleMode angle_mode,
                                         const WithIntegrals& with_integrals);

// The value of a function of a list, such as mean, for these numbers; `counts` says how often each
// is there, or is empty. Not for Least and Greatest of several numbers, nor for a whole line such
// as stats(L). `name` is that of the list, for a message, or "".
std::expected<double, std::string> value_of_list(const SpecialFunction& function,
                                                 const std::vector<double>& numbers,
                                                 const std::vector<double>& counts,
                                                 const std::string& name);

}  // namespace calc::sheet

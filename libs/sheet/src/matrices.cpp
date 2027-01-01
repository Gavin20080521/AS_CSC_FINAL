#include "matrices.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/display.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/exact.hpp"
#include "calc/sheet/special.hpp"
#include "elimination.hpp"
#include "failure.hpp"
#include "linear_form.hpp"
#include "names.hpp"
#include "quantity.hpp"

namespace calc::sheet {
namespace {

using Numbers = std::vector<Quantity>;

std::unexpected<Problem> wrong(const Expression& e, std::string message) {
    return std::unexpected(Problem{.message = std::move(message), .from = e.from, .to = e.to});
}

ExpressionPtr make(const Expression& at, Expression e) {
    e.from = at.from;
    e.to = at.to;
    return std::make_shared<const Expression>(std::move(e));
}

// The parts of an expression that it has itself. A function that it calls has its own.
std::size_t count_of_parts(const Expression& e) {
    return e.kind == Kind::Call ? 1 : e.parts.size();
}

// "3 columns", "1 row"
std::string counted(std::size_t count, std::string_view what) {
    return std::format("{} {}{}", count, what, count == 1 ? "" : "s");
}
std::string size_of(const Grid& grid) {
    return counted(grid.rows, "row") + " and " + counted(grid.columns, "column");
}

bool has_dots(const Expression& list) {
    return std::ranges::contains(list.parts, Kind::Dots, &Expression::kind);
}

// "x", if the value changes with x or from row to row of a table, or "".
std::string changing_name(const Expression& e) {
    if (e.kind == Kind::Parameter || e.kind == Kind::Column) return shown_name(e.name);
    const std::size_t first = e.kind == Kind::Integral ? 1 : 0;  // the x inside is its own
    for (std::size_t k = first; k < count_of_parts(e); ++k) {
        if (std::string name = changing_name(*e.parts[k]); !name.empty()) return name;
    }
    return "";
}

// Whether there is a [ in it, so that it is long in a message.
bool has_brackets(const Expression& e) {
    return e.kind == Kind::List || std::ranges::any_of(e.parts, [](const ExpressionPtr& part) {
               return has_brackets(*part);
           });
}

// A part of the expression, whose matrices were calculated.
struct Part {
    const Expression* typed = nullptr;  // as it was before
    ExpressionPtr expression{};         // a number or a list, or null for a matrix
    GridPtr matrix{};
    // Of a list that was calculated here. `expression` has them too, but only as doubles.
    std::shared_ptr<const Numbers> numbers{};
    // What a list is beside another one that it is multiplied with: u A is a row, and A v is a
    // column. So u A v and u (A v) are one number, but u v has the products number by number.
    enum class Side { None, Row, Column } side = Side::None;

    // What a message calls it: "A", "A^-1", or "" if it has no short name.
    std::string name() const { return has_brackets(*typed) ? "" : text_of_part(*typed); }
    std::string name_or(std::string_view other) const {
        const std::string own = name();
        return own.empty() ? std::string(other) : own;
    }
};
using Found = std::expected<Part, Problem>;

Problem not_a_number(const Expression& at, const std::string& name) {
    return {.message = name.empty() ? "This is a matrix, but here a single number is needed"
                                    : name + " is a matrix, but here a single number is needed",
            .from = at.from,
            .to = at.to};
}

// A sum of numbers as large as `size`; or 0 if it is nothing beside them but what rounding left.
Quantity settled(const Quantity& sum, double size) {
    constexpr double kLastDigit = 5e-11;
    return sum.is_zero() && sum.error() <= kLastDigit * size ? Quantity() : sum;
}

// The row times the column, for each row of `a` and each column of `b`.
Grid product_of(const Grid& a, const Grid& b) {
    Grid product(a.rows, b.columns);
    for (std::size_t row = 0; row < a.rows; ++row) {
        for (std::size_t column = 0; column < b.columns; ++column) {
            Quantity sum;
            double size = 0;
            for (std::size_t k = 0; k < a.columns; ++k) {
                const Quantity& left = a.at(row, k);
                const Quantity& right = b.at(k, column);
                // Most numbers of many matrices are 0.
                if ((left.is_exact() && left.is_zero()) || (right.is_exact() && right.is_zero())) {
                    continue;
                }
                const Quantity next = left * right;
                size = std::fmax(size, std::fabs(next.value()));
                sum = sum + next;
            }
            product.at(row, column) = settled(sum, size);
        }
    }
    return product;
}

Grid identity_of(std::size_t size) {
    Grid grid(size, size);
    for (std::size_t k = 0; k < size; ++k) grid.at(k, k) = Quantity(1);
    return grid;
}

Grid transposed(const Grid& grid) {
    Grid result(grid.columns, grid.rows);
    for (std::size_t row = 0; row < grid.rows; ++row) {
        for (std::size_t column = 0; column < grid.columns; ++column) {
            result.at(column, row) = grid.at(row, column);
        }
    }
    return result;
}

Grid as_row(Numbers numbers) {
    Grid grid;
    grid.rows = 1;
    grid.columns = numbers.size();
    grid.numbers = std::move(numbers);
    return grid;
}
Grid as_column(Numbers numbers) {
    Grid grid = as_row(std::move(numbers));
    std::swap(grid.rows, grid.columns);
    return grid;
}

class MatrixCalculator {
  public:
    MatrixCalculator(const Values& values, expr::AngleMode angle_mode,
                     const WithIntegrals& with_integrals)
        : values_(values), angle_mode_(angle_mode), with_integrals_(with_integrals) {}

    // This is recursive, so each case has a function of its own: they need much more of the stack.
    Found part(const ExpressionPtr& e) {
        switch (e->kind) {
            case Kind::NamedMatrix:
                return named_matrix(e);
            case Kind::List:
                return list(e);
            case Kind::Index:
                return index(e);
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
                return power(e);
            case Kind::Builtin:
                return e->builtin->id == expr::Builtin::Abs ? absolute(e) : other(e);
            case Kind::Special:
                return special(e);
            default:
                return e->parts.empty() ? unchanged(e) : other(e);
        }
    }

    std::expected<Equality, Problem> compared(const Part& left, const Part& right) const {
        const auto numbers_in = [this](const Part& part) {
            return part.matrix ? std::expected<Numbers, Problem>(part.matrix->numbers)
                               : numbers_of(part);
        };
        const auto a = numbers_in(left);
        if (!a) return std::unexpected(a.error());
        const auto b = numbers_in(right);
        if (!b) return std::unexpected(b.error());
        // How many rows there are. For a list beside a matrix, it can be as many as that has.
        const auto rows_of = [](const Part& part, const Part& other) {
            if (part.matrix) return part.matrix->rows;
            const bool is_line = other.matrix && (other.matrix->rows == 1 ||  //
                                                  other.matrix->columns == 1);
            return is_line ? other.matrix->rows : 0;
        };
        if (a->size() != b->size() || rows_of(left, right) != rows_of(right, left)) {
            return Equality::Different;
        }
        Equality found = Equality::Same;
        for (std::size_t k = 0; k < a->size(); ++k) {
            const Quantity& x = (*a)[k];
            const Quantity& y = (*b)[k];
            if ((x - y).is_zero()) continue;
            if (expr::format_for_display(x.value()) != expr::format_for_display(y.value())) {
                return Equality::Different;
            }
            found = Equality::SameDigits;
        }
        return found;
    }

    // Whether the numbers are right as far as they are shown. Each keeps how far it can be from the
    // right one until then.
    static std::optional<Problem> why_not_shown(const Expression& e,
                                                std::span<const Quantity> numbers) {
        const auto problem = [&e](std::string_view message) {
            return Problem{.message = std::string(message), .from = e.from, .to = e.to};
        };
        if (!std::ranges::all_of(
                numbers, [](const Quantity& number) { return std::isfinite(number.value()); })) {
            return problem("This is too large. Numbers go up to about 1.8·10^308");
        }
        if (!are_accurate(numbers)) return problem(kNotAccurate);
        return std::nullopt;
    }

    // 0 for a number that can only be something else because of rounding, or the number itself.
    static Quantity shown(const Quantity& number) { return number.is_zero() ? Quantity() : number; }

  private:
    static constexpr std::string_view kNotAccurate = "This cannot be calculated accurately";

    // ---- Parts ----

    static Part unchanged(const ExpressionPtr& e) { return {.typed = e.get(), .expression = e}; }
    static Found matrix(const ExpressionPtr& e, Grid grid) {
        if (grid.numbers.size() > kMostInMatrix) return too_large(*e);
        return Part{.typed = e.get(), .matrix = std::make_shared<const Grid>(std::move(grid))};
    }
    static std::unexpected<Problem> too_large(const Expression& e) {
        return wrong(e, std::format("A matrix can have at most {} numbers, such as 20 rows of 20",
                                    kMostInMatrix));
    }
    Found named_matrix(const ExpressionPtr& e) const {
        return Part{.typed = e.get(), .matrix = values_.matrices.at(e->name)};
    }

    static Found number(const ExpressionPtr& e, const Quantity& value) {
        if (auto problem = why_not_shown(*e, std::span(&value, 1))) {
            return std::unexpected(std::move(*problem));
        }
        return Part{.typed = e.get(), .expression = make(*e, {.value = shown(value).value()})};
    }
    static Found list_of(const ExpressionPtr& e, Numbers numbers) {
        if (auto problem = why_not_shown(*e, numbers)) return std::unexpected(std::move(*problem));
        Expression list{.kind = Kind::List};
        for (Quantity& value : numbers) {
            value = shown(value);
            list.parts.push_back(make(*e, {.value = value.value()}));
        }
        return Part{.typed = e.get(),
                    .expression = make(*e, std::move(list)),
                    .numbers = std::make_shared<const Numbers>(std::move(numbers))};
    }

    // `e` with these parts in the place of its own, none of which is a matrix.
    static Found rebuilt(const ExpressionPtr& e, std::span<const Part> parts) {
        std::size_t next = 0;
        return Part{.typed = e.get(),
                    .expression = with_parts(e, parts.size(), [&](const ExpressionPtr&) {
                        return parts[next++].expression;
                    })};
    }

    // Anything that takes only numbers and lists
    Found other(const ExpressionPtr& e) {
        std::vector<Part> parts;
        for (std::size_t k = 0; k < count_of_parts(*e); ++k) {
            Found found = part(e->parts[k]);
            if (!found) return found;
            if (found->matrix) {
                return std::unexpected(not_a_number(*e->parts[k], found->name()));
            }
            parts.push_back(std::move(*found));
        }
        return rebuilt(e, parts);
    }

    // ---- Numbers ----

    // The value of an expression that is a single number, as a fraction if it can be one.
    std::expected<Quantity, Problem> number_of(const ExpressionPtr& e) const {
        if (const std::string name = changing_name(*e); !name.empty()) {
            return wrong(*e, std::format("A matrix cannot have {} in it yet", name));
        }
        ExpressionPtr ready = e;
        if (has_lists(*e)) {
            const auto found = without_lists(e, values_, angle_mode_, with_integrals_);
            if (!found) return std::unexpected(found.error());
            if (!found->expression) {
                return wrong(*e, "This is a list, but here a single number is needed");
            }
            ready = found->expression;
        }
        const auto with_values = with_integrals_(ready);
        if (!with_values) return std::unexpected(with_values.error());
        auto form = linear_form(*with_values, 0, angle_mode_);
        if (!form) return std::unexpected(std::move(form.error().problem));
        return std::move(form->constant);
    }

    // The numbers of a list; or the only one, if it is a single number.
    std::expected<Numbers, Problem> numbers_of(const Part& list) const {
        if (list.numbers) return *list.numbers;
        const Expression& e = *list.expression;
        Numbers numbers;
        if (!is_list(e) || (e.kind == Kind::List && !has_dots(e))) {
            const std::span<const ExpressionPtr> items =
                is_list(e) ? std::span(e.parts) : std::span(&list.expression, 1);
            for (const ExpressionPtr& item : items) {
                auto value = number_of(item);
                if (!value) return std::unexpected(std::move(value.error()));
                numbers.push_back(std::move(*value));
            }
            return numbers;
        }
        const auto found = without_lists(list.expression, values_, angle_mode_, with_integrals_);
        if (!found) return std::unexpected(found.error());
        if (!found->list) {
            return wrong(e, std::format("A matrix cannot have {} in it yet", changing_name(e)));
        }
        std::span<const double> values = found->list->numbers;
        // A column of a table can end above the last row.
        while (!values.empty() && std::isnan(values.back())) {
            values = values.first(values.size() - 1);
        }
        const std::string name = found->name.empty() ? "This list" : found->name;
        if (values.empty()) return wrong(e, name + " has no numbers");
        if (values.size() > kMostInMatrix) return too_large(e);
        for (const double value : values) {
            if (std::isnan(value)) {
                return wrong(e,
                             std::format("{} has no number in row {}", name, numbers.size() + 1));
            }
            numbers.push_back(Quantity::of(value));
        }
        return numbers;
    }

    // ---- Writing matrices ----

    // [2, 1; 1, -1], or [u, v], whose rows are the lists u and v. Without a list in it, it is a
    // list itself. [A] is A.
    Found list(const ExpressionPtr& e) {
        std::vector<Part> rows;
        bool has_rows = false;
        for (const ExpressionPtr& inner : e->parts) {
            // The rows of [u; v] are the lists u and v, and those of [1; 2; 3] have one number.
            const bool is_row = inner->kind == Kind::List;
            const bool single = is_row && inner->parts.size() == 1;
            const ExpressionPtr& row = single ? inner->parts[0] : inner;
            Found found = row->kind == Kind::Dots ? Found(unchanged(row)) : part(row);
            if (!found) return found;
            if (found->matrix && e->parts.size() == 1) return found;
            if (found->matrix) {
                return wrong(*inner, "A matrix cannot be a part of another one yet");
            }
            has_rows = has_rows || is_row || is_list(*found->expression);
            rows.push_back(std::move(*found));
        }
        if (!has_rows) return rebuilt(e, rows);
        if (has_dots(*e)) return wrong(*e, "… cannot stand for rows of a matrix");
        Grid grid;
        for (const Part& row : rows) {
            auto numbers = numbers_of(row);
            if (!numbers) return std::unexpected(std::move(numbers.error()));
            if (grid.rows > 0 && numbers->size() != grid.columns) {
                return different_rows(*row.expression, grid, numbers->size());
            }
            ++grid.rows;
            grid.columns = numbers->size();
            std::ranges::move(*numbers, std::back_inserter(grid.numbers));
            if (grid.numbers.size() > kMostInMatrix) return too_large(*e);
        }
        return matrix(e, std::move(grid));
    }

    static std::unexpected<Problem> different_rows(const Expression& row, const Grid& before,
                                                   std::size_t count) {
        Problem problem =
            wrong(row, std::format("Row {} of this matrix has {}, but the rows above have {}",
                                   before.rows + 1, counted(count, "number"), before.columns))
                .error();
        if (before.rows == 1) {
            problem.message = std::format("Row 1 of this matrix has {}, but row 2 has {}",
                                          counted(before.columns, "number"), count);
        }
        problem.unfinished = problem.can_wait = true;  // most likely it is still being typed
        return std::unexpected(std::move(problem));
    }

    // identity(3)
    Found identity(const ExpressionPtr& e) {
        constexpr double kMost = 20;
        const Found size = part(e->parts[0]);
        if (!size) return size;
        if (size->matrix) return std::unexpected(not_a_number(*e->parts[0], size->name()));
        const auto value = number_of(size->expression);
        if (!value) return std::unexpected(value.error());
        const double n = value->value();
        if (!(n >= 1 && n <= kMost) || std::trunc(n) != n) {
            return wrong(*e->parts[0],
                         std::format("identity needs a whole number from 1 to {}", kMost));
        }
        return matrix(e, identity_of(static_cast<std::size_t>(n)));
    }

    // ---- Parts of a matrix ----

    // A[1, 2] is a number, and A[2] is a row. But [A][B] is a product, as a TI-84 writes it.
    Found index(const ExpressionPtr& e) {
        const Found base = part(e->parts[0]);
        if (!base) return base;
        const Found place = part(e->parts[1]);
        if (!place) return place;
        if (place->matrix) return multiplied(e, *base, *place);
        if (!base->matrix) return rebuilt(e, std::vector{*base, *place});
        const auto places = numbers_of(*place);
        if (!places) return std::unexpected(places.error());
        const Grid& grid = *base->matrix;
        if (places->size() > 2) return no_such_place(e, *base, *place, "");
        std::array<std::size_t, 2> at{};
        for (std::size_t k = 0; k < places->size(); ++k) {
            const double number = (*places)[k].value();
            if (!(number >= 1) || std::trunc(number) != number) {
                return wrong(*e->parts[1],
                             std::format("The numbers in [ ] have to be whole numbers from 1, but "
                                         "one is {}",
                                         shown_number(number)));
            }
            const std::size_t count = k == 0 ? grid.rows : grid.columns;
            const std::string_view what = k == 0 ? "row" : "column";
            if (number > static_cast<double>(count)) {
                return no_such_place(
                    e, *base, *place,
                    std::format("{} has {}, so there is no {} {}", base->name_or("This matrix"),
                                counted(count, what), what, shown_number(number)));
            }
            at[k] = static_cast<std::size_t>(number) - 1;
        }
        if (places->size() == 2) return number(e, grid.at(at[0], at[1]));
        const auto first = grid.numbers.begin() + static_cast<std::ptrdiff_t>(at[0] * grid.columns);
        return list_of(e, Numbers(first, first + static_cast<std::ptrdiff_t>(grid.columns)));
    }

    // A[5, 1] is most likely meant as A times [5, 1].
    static std::unexpected<Problem> no_such_place(const ExpressionPtr& e, const Part& base,
                                                  const Part& place, std::string message) {
        if (message.empty()) {
            message = "For a number of a matrix, write its row and its column, as in A[1, 2]";
        }
        Problem problem = wrong(*e->parts[1], std::move(message)).error();
        const Expression& list = *e->parts[1];
        if (list.kind == Kind::List && !has_dots(list) &&
            list.parts.size() == base.matrix->columns) {
            problem.message += ". To multiply, write a · before the [";
            problem.instead = "*" + list_text(*place.typed, input_text);
        }
        return std::unexpected(std::move(problem));
    }

    // ---- Operations ----

    // The matrix, with each of its numbers changed.
    template <class Change>
    static Found each(const ExpressionPtr& e, const Part& a, Change change) {
        Grid grid = *a.matrix;
        for (Quantity& number : grid.numbers) number = change(number);
        return matrix(e, std::move(grid));
    }

    Found negative(const ExpressionPtr& e) {
        const Found inside = part(e->parts[0]);
        if (!inside) return inside;
        if (!inside->matrix) return rebuilt(e, std::span(&*inside, 1));
        return each(e, *inside, [](const Quantity& number) { return -number; });
    }

    Found sum(const ExpressionPtr& e) {
        const Found left = part(e->parts[0]);
        if (!left) return left;
        const Found right = part(e->parts[1]);
        if (!right) return right;
        if (!left->matrix && !right->matrix) return rebuilt(e, std::vector{*left, *right});
        const bool minus = e->kind == Kind::Subtract;
        if (!left->matrix || !right->matrix) {
            const Part& single = left->matrix ? *right : *left;
            return wrong(*e, std::format("A matrix and a {} cannot be {}",
                                         is_list(*single.expression) ? "list" : "number",
                                         minus ? "subtracted" : "added"));
        }
        const Grid& b = *right->matrix;
        if (left->matrix->rows != b.rows || left->matrix->columns != b.columns) {
            return wrong(*e, std::format("{} has {}, but {} has {}",
                                         left->name_or("The first matrix"), size_of(*left->matrix),
                                         right->name_or("the second one"), size_of(b)));
        }
        std::size_t next = 0;
        return each(e, *left, [&](const Quantity& number) {
            const Quantity& other = b.numbers[next++];
            return settled(minus ? number - other : number + other, std::fabs(number.value()));
        });
    }

    Found product(const ExpressionPtr& e) {
        const Found left = part(e->parts[0]);
        if (!left) return left;
        const Found right = part(e->parts[1]);
        if (!right) return right;
        return multiplied(e, *left, *right);
    }

    Found multiplied(const ExpressionPtr& e, const Part& left, const Part& right) const {
        using enum Part::Side;
        const auto is_vector = [](const Part& part) {
            return !part.matrix && is_list(*part.expression);
        };
        const bool one_number =
            is_vector(left) && is_vector(right) &&
            (left.side == Row || (left.side == None && right.side == Column));  // u A v
        if (!left.matrix && !right.matrix && !one_number)
            return rebuilt(e, std::array{left, right});
        for (const auto& [a, factor] : {std::pair(&left, &right), std::pair(&right, &left)}) {
            if (!a->matrix || factor->matrix || is_vector(*factor)) continue;
            const auto value = number_of(factor->expression);
            if (!value) return std::unexpected(value.error());
            return each(e, *a, [&value](const Quantity& number) { return *value * number; });
        }
        // A list is a column behind a matrix, and a row before one.
        const auto grid_of = [this](const Part& part, bool row) -> std::expected<Grid, Problem> {
            if (part.matrix) return *part.matrix;
            auto numbers = numbers_of(part);
            if (!numbers) return std::unexpected(std::move(numbers.error()));
            return row ? as_row(std::move(*numbers)) : as_column(std::move(*numbers));
        };
        const auto a = grid_of(left, true);
        if (!a) return std::unexpected(a.error());
        const auto b = grid_of(right, false);
        if (!b) return std::unexpected(b.error());
        if (a->columns != b->rows) return do_not_fit(*e, left, *a, right, *b);
        if (a->rows * b->columns > kMostInMatrix) return too_large(*e);
        Grid found = product_of(*a, *b);
        if (left.matrix && right.matrix) return matrix(e, std::move(found));
        if (a->rows == 1 && !right.matrix) return number(e, found.numbers.front());  // u^T v too
        Found vector = list_of(e, std::move(found.numbers));
        if (vector) vector->side = left.matrix ? Column : Row;
        return vector;
    }

    // Why there is no product: "A has 3 columns, but B has 2 rows".
    static std::unexpected<Problem> do_not_fit(const Expression& e, const Part& left, const Grid& a,
                                               const Part& right, const Grid& b) {
        const std::string first = left.name_or(left.matrix ? "The first matrix" : "The list");
        std::string second = right.name_or(!right.matrix  ? "the list"
                                           : !left.matrix ? "the matrix"
                                                          : "the second one");
        if (left.matrix && right.matrix && first == second) {
            return wrong(e, std::format("Only a square matrix can be multiplied by itself, but {} "
                                        "has {}",
                                        first, size_of(a)));
        }
        return wrong(e, std::format("{} has {}, but {} has {}", first,
                                    counted(a.columns, left.matrix ? "column" : "number"), second,
                                    counted(b.rows, right.matrix ? "row" : "number")));
    }

    // A/2
    Found quotient(const ExpressionPtr& e) {
        const Found above = part(e->parts[0]);
        if (!above) return above;
        const Found below = part(e->parts[1]);
        if (!below) return below;
        if (below->matrix) {
            const std::string name = below->name();
            return wrong(*e, name.empty()
                                 ? "Nothing can be divided by a matrix. Multiply by its inverse, "
                                   "as in A^-1"
                                 : std::format("Nothing can be divided by the matrix {0}. Multiply "
                                               "by its inverse, {0}^-1",
                                               name));
        }
        if (!above->matrix) return rebuilt(e, std::vector{*above, *below});
        const auto value = number_of(below->expression);
        if (!value) return std::unexpected(value.error());
        if (value->is_zero()) {
            const ExpressionPtr one = make(*e, {.value = 1, .name = "1"});
            Problem problem = why_no_value(
                measure(make(*e, {.kind = Kind::Divide, .parts = {one, below->expression}})),
                angle_mode_);
            if (problem.message.empty()) return wrong(*e, std::string(kNotAccurate));
            return std::unexpected(std::move(problem));
        }
        return each(e, *above, [&value](const Quantity& number) { return number / *value; });
    }

    // A^2, A^0 and A^-1
    Found power(const ExpressionPtr& e) {
        const Found base = part(e->parts[0]);
        if (!base) return base;
        const Found exponent = part(e->parts[1]);
        if (!exponent) return exponent;
        if (exponent->matrix) {
            return std::unexpected(not_a_number(*e->parts[1], exponent->name()));
        }
        if (!base->matrix) return rebuilt(e, std::vector{*base, *exponent});
        const auto value = number_of(exponent->expression);
        if (!value) return std::unexpected(value.error());
        constexpr double kMost = 1e9;
        const double n = value->value();
        if (std::trunc(n) != n || std::fabs(n) > kMost) {
            std::string message = "Only whole powers of a matrix can be calculated";
            if (e->parts[1]->name == kTransposed) {
                message += std::format(
                    ", but T is {}. For the transposed matrix, write "
                    "transpose({})",
                    shown_number(n), base->name_or("A"));
            }
            return wrong(*e, std::move(message));
        }
        const Grid& grid = *base->matrix;
        if (grid.rows != grid.columns) return not_square(*e, *base, n < 0 ? "has an inverse" : "");
        Grid factor = grid;
        if (n < 0) {
            auto found = inverse(*e, *base);
            if (!found) return std::unexpected(std::move(found.error()));
            factor = std::move(*found);
        }
        Grid result = identity_of(grid.rows);
        for (auto left = static_cast<std::uint64_t>(std::fabs(n)); left > 0; left >>= 1) {
            if ((left & 1) != 0) result = product_of(result, factor);
            if (left > 1) factor = product_of(factor, factor);
        }
        return matrix(e, std::move(result));
    }

    static std::unexpected<Problem> not_square(const Expression& e, const Part& a,
                                               std::string_view what) {
        return wrong(e, std::format("Only a square matrix {}, but {} has {}",
                                    what.empty() ? "can be multiplied by itself" : what,
                                    a.name_or("this one"), size_of(*a.matrix)));
    }

    static std::expected<Grid, Problem> inverse(const Expression& e, const Part& a) {
        const std::size_t size = a.matrix->rows;
        Grid both(size, 2 * size);
        for (std::size_t row = 0; row < size; ++row) {
            for (std::size_t column = 0; column < size; ++column) {
                both.at(row, column) = a.matrix->at(row, column);
            }
            both.at(row, size + row) = Quantity(1);
        }
        const Reduced found = reduced(std::move(both), size);
        if (!found.is_certain) return wrong(e, std::string(kNotAccurate));
        if (found.pivots.size() < size) {
            return wrong(
                e, a.name_or("This matrix") + " has no inverse, because its determinant is 0");
        }
        Grid result(size, size);
        for (std::size_t row = 0; row < size; ++row) {
            for (std::size_t column = 0; column < size; ++column) {
                result.at(row, column) = found.grid.at(row, size + column);
            }
        }
        return result;
    }

    // ---- Functions ----

    Found determinant(const ExpressionPtr& e, const Part& a) const {
        if (a.matrix->rows != a.matrix->columns) return not_square(*e, a, "has a determinant");
        const Reduced found = reduced(*a.matrix, a.matrix->columns);
        if (!found.is_certain) return wrong(*e, std::string(kNotAccurate));
        return number(e, found.determinant);
    }

    // |A| is the determinant of A.
    Found absolute(const ExpressionPtr& e) {
        const Found inside = part(e->parts[0]);
        if (!inside) return inside;
        return inside->matrix ? determinant(e, *inside) : rebuilt(e, std::span(&*inside, 1));
    }

    Found special(const ExpressionPtr& e) {
        const SpecialId id = e->special->id;
        if (id == SpecialId::Identity) return identity(e);
        if (takes_matrix(id)) return of_matrix(e);
        const bool vectors =
            id == SpecialId::Dot || id == SpecialId::Cross || id == SpecialId::Norm;
        std::vector<Part> parts;
        for (const ExpressionPtr& inner : e->parts) {
            Found found = part(inner);
            if (!found) return found;
            if (found->matrix && vectors) {
                const Grid& grid = *found->matrix;
                if (grid.rows == 1 || grid.columns == 1) {  // [1; 2; 3] is a vector too
                    found = list_of(inner, grid.numbers);
                    if (!found) return found;
                } else if (id == SpecialId::Norm && e->parts.size() == 1) {
                    return norm(e, grid);
                }
            }
            if (found->matrix) return not_a_list(*e, *inner, *found);
            parts.push_back(std::move(*found));
        }
        return rebuilt(e, parts);
    }

    // What to say to mean(A).
    static std::unexpected<Problem> not_a_list(const Expression& e, const Expression& inner,
                                               const Part& matrix) {
        const std::string name = matrix.name();
        if (!takes_list(e.special->id)) return std::unexpected(not_a_number(inner, name));
        std::string message = std::format("{}, but {} is a matrix", what_it_takes(*e.special),
                                          name.empty() ? "this" : name);
        if (inner.kind == Kind::NamedMatrix) {
            message = std::format("{0} takes a list, but {1} is a matrix. {1}[1] is its first row",
                                  e.special->name, name);
        }
        return wrong(inner, std::move(message));
    }

    // The length of a matrix, as if its numbers were those of one list
    static Found norm(const ExpressionPtr& e, const Grid& grid) {
        Quantity sum;
        for (const Quantity& number : grid.numbers) sum = sum + number * number;
        const Found squared = number(e, sum);
        if (!squared) return squared;
        return Part{.typed = e.get(),
                    .expression = make(*e, {.kind = Kind::Builtin,
                                            .builtin = expr::find_builtin("sqrt"),
                                            .parts = {squared->expression}})};
    }

    // det(A), rref(A), and A^T, which can also be the row of a list
    Found of_matrix(const ExpressionPtr& e) {
        const Found a = part(e->parts[0]);
        if (!a) return a;
        const SpecialId id = e->special->id;
        if (id == SpecialId::Transposed && !a->matrix && is_list(*a->expression)) {
            auto numbers = numbers_of(*a);
            if (!numbers) return std::unexpected(std::move(numbers.error()));
            return matrix(e, as_row(std::move(*numbers)));
        }
        if (!a->matrix) {
            const std::string name = a->name();
            const std::string_view what = is_list(*a->expression) ? "a list" : "a single number";
            const std::string takes = what_it_takes(*e->special);
            return wrong(*e,
                         name.empty() ? takes : std::format("{} is {}, but {}", name, what, takes));
        }
        if (id == SpecialId::Determinant) return determinant(e, *a);
        if (id == SpecialId::Transposed) return matrix(e, transposed(*a->matrix));
        Reduced found = reduced(*a->matrix, a->matrix->columns);
        if (!found.is_certain) return wrong(*e, std::string(kNotAccurate));
        return matrix(e, std::move(found.grid));
    }

    const Values& values_;
    expr::AngleMode angle_mode_;
    const WithIntegrals& with_integrals_;
};

}  // namespace

bool has_matrices(const Expression& e) {
    if (e.kind == Kind::NamedMatrix) return true;
    if (e.kind == Kind::List && value_kind(e) == ValueKind::Matrix) return true;
    if (e.kind == Kind::Special &&
        (e.special->id == SpecialId::Identity || takes_matrix(e.special->id))) {
        return true;
    }
    const std::span parts = std::span(e.parts).first(count_of_parts(e));
    return std::ranges::any_of(parts,
                               [](const ExpressionPtr& part) { return has_matrices(*part); });
}

ExpressionPtr with_transposed(const ExpressionPtr& e, const Values& values) {
    const ExpressionPtr changed =
        with_parts(e, count_of_parts(*e),
                   [&values](const ExpressionPtr& part) { return with_transposed(part, values); });
    const bool has_t =
        e->kind == Kind::Power && e->parts[1]->name == kTransposed &&
        (e->parts[1]->kind == Kind::Variable || e->parts[1]->kind == Kind::Parameter);
    if (!has_t || value_kind(*changed->parts[0], &values) == ValueKind::Number) return changed;
    return make(*e, {.kind = Kind::Special,
                     .name = std::string(kTransposed),
                     .special = &special(SpecialId::Transposed),
                     .parts = {changed->parts[0]}});
}

std::expected<WithoutMatrices, Problem> without_matrices(const ExpressionPtr& prepared,
                                                         const Values& values,
                                                         expr::AngleMode angle_mode,
                                                         const WithIntegrals& with_integrals) {
    const Found found = MatrixCalculator(values, angle_mode, with_integrals).part(prepared);
    if (!found) return std::unexpected(found.error());
    if (!found->matrix) return WithoutMatrices{.expression = found->expression};
    Grid grid = *found->matrix;
    if (auto problem = MatrixCalculator::why_not_shown(*prepared, grid.numbers)) {
        return std::unexpected(std::move(*problem));
    }
    for (Quantity& number : grid.numbers) number = MatrixCalculator::shown(number);
    return WithoutMatrices{.matrix = std::make_shared<const Grid>(std::move(grid)),
                           .name = found->name()};
}

Problem not_a_number(const WithoutMatrices& found) { return not_a_number({}, found.name); }

std::expected<Equality, Problem> compared(const ExpressionPtr& left, const ExpressionPtr& right,
                                          const Values& values, expr::AngleMode angle_mode,
                                          const WithIntegrals& with_integrals) {
    MatrixCalculator calculator(values, angle_mode, with_integrals);
    const Found a = calculator.part(left);
    if (!a) return std::unexpected(a.error());
    const Found b = calculator.part(right);
    if (!b) return std::unexpected(b.error());
    return calculator.compared(*a, *b);
}

}  // namespace calc::sheet

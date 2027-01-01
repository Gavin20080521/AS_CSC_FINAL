#include "calc/sheet/lists.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "calc/expr/display.hpp"
#include "calc/graph/x_values.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/exact.hpp"
#include "calc/sheet/special.hpp"
#include "calc/stats/summary.hpp"
#include "names.hpp"

namespace calc::sheet {
namespace {

constexpr double kNoNumber = std::numeric_limits<double>::quiet_NaN();
// The most steps for all the numbers of a list, so that each key that is typed shows its result at
// once.
constexpr std::size_t kMostSteps = 5'000'000;
constexpr std::string_view kTooLong = "This takes too long to calculate";
constexpr std::string_view kTooLarge = "This is too large. Numbers go up to about 1.8·10^308";

std::string count_of_numbers(std::size_t count) {
    return std::format("{} {}", count, count == 1 ? "number" : "numbers");
}

std::unexpected<Problem> wrong(const Expression& e, std::string_view message) {
    return std::unexpected(Problem{.message = std::string(message), .from = e.from, .to = e.to});
}

ExpressionPtr make(const Expression& at, Expression e) {
    e.from = at.from;
    e.to = at.to;
    return std::make_shared<const Expression>(std::move(e));
}

// Whether the value changes with x, from row to row of a table, or with a letter of a fit.
bool changes(const Expression& e) {
    if (e.kind == Kind::Parameter || e.kind == Kind::Column) return true;
    if (e.kind == Kind::Call) return changes(*e.parts[0]);
    if (e.kind == Kind::Integral) return changes(*e.parts[1]) || changes(*e.parts[2]);
    return std::ranges::any_of(e.parts, [](const ExpressionPtr& part) { return changes(*part); });
}

// The parts of an expression that it has itself. A function that it calls has its own.
std::size_t count_of_parts(const Expression& e) {
    return e.kind == Kind::Call ? 1 : e.parts.size();
}

// A number of a list in the place of that list. For messages it has a name, "L[2]", or its digits,
// if they are all of it.
ExpressionPtr number_of_list(const Expression& at, const std::string& name, std::size_t row,
                             double value) {
    if (!name.empty()) {
        return make(
            at,
            {.kind = Kind::Variable, .value = value, .name = std::format("{}[{}]", name, row + 1)});
    }
    std::string digits = expr::format_for_display(std::fabs(value));
    if (std::strtod(digits.c_str(), nullptr) != std::fabs(value)) digits.clear();
    ExpressionPtr number = make(at, {.value = std::fabs(value), .name = std::move(digits)});
    return value < 0 ? make(at, {.kind = Kind::Negate, .parts = {std::move(number)}}) : number;
}

// How far it is from one number to the next in [0.2, 0.3, ..., 1]: 0.1, and not the
// 0.09999999999999998 that the difference of the two doubles is.
double step_between(double from, double to) {
    const double step = to - from;
    const double rounded = std::strtod(std::format("{:.12g}", step).c_str(), nullptr);
    const double rounding =
        4 * std::numeric_limits<double>::epsilon() * std::max(std::fabs(from), std::fabs(to));
    return std::fabs(rounded - step) <= rounding ? rounded : step;
}

// Adds the numbers that ... stands for, up to `to`. The step is that between those from `start` on,
// which are at least one. Returns what is wrong, or "".
std::string go_on(std::vector<double>& numbers, std::size_t start, double to) {
    const std::vector<double> before(numbers.begin() + static_cast<std::ptrdiff_t>(start),
                                     numbers.end());
    const double from = before.front();
    double step = to < from ? -1 : 1;
    if (before.size() > 1) {
        step = step_between(before[0], before[1]);
        if (step == 0) return "The numbers before ... have to go up or down";
        for (std::size_t k = 2; k < before.size(); ++k) {
            if (std::fabs(before[k] - before[k - 1] - step) <= 1e-9 * std::fabs(step)) continue;
            return "The numbers before ... have to go in equal steps, as in [1, 3, ..., 21]";
        }
    }
    const double steps = to / step - from / step;
    if (steps < static_cast<double>(before.size()) - 1 - 1e-9) {
        return std::format("Steps of {} do not lead from {} to {}", shown_number(step),
                           shown_number(before.back()), shown_number(to));
    }
    const std::string too_many = std::format("A list can have at most {} numbers", kMaxListLength);
    if (!(steps < static_cast<double>(kMaxListLength))) return too_many;
    const auto all = graph::x_values({.from = from, .to = to, .step = step}, kMaxListLength + 1);
    if (!all || start + all->size() > kMaxListLength) return too_many;
    for (std::size_t k = before.size(); k < all->size(); ++k) numbers.push_back((*all)[k]);
    return "";
}

// Whether the frequencies are possible ones. For a median and the like they have to be whole.
std::string why_no_counts(const SpecialFunction& function, const std::vector<double>& counts) {
    const bool any =
        function.id == SpecialId::Sum || function.id == SpecialId::Average ||
        function.id == SpecialId::Count || function.id == SpecialId::PopulationDeviation ||
        function.id == SpecialId::PopulationVariance || function.id == SpecialId::Histogram;
    for (const double count : counts) {
        if (count < 0) {
            return "How often a number is there cannot be negative, but one is " +
                   shown_number(count);
        }
        if (!any && std::trunc(count) != count) {
            return std::format(
                "For {}, how often a number is there has to be a whole number, but one is {}",
                function.name, shown_number(count));
        }
    }
    return "";
}

// One of the lists in an expression. While that is calculated, a Column stands for each list, whose
// value is -1 for the first one, -2 for the second one and so on: a column of a table, or a letter
// of a fit, is 0 or more.
struct List {
    std::string name{};  // "L", or "" for [3, 5, 8]
    ListPtr numbers{};
    std::vector<ExpressionPtr> items{};  // instead of numbers, if they change with x

    bool has(std::size_t row) const { return !numbers || !std::isnan(numbers->numbers[row]); }
};
std::size_t index_of_list(const Expression& column) {
    return static_cast<std::size_t>(-column.value) - 1;
}

// A part of the expression, whose lists were calculated.
struct Part {
    ExpressionPtr expression{};
    std::vector<std::size_t> lists{};    // those in it. Without one, it is a single number.
    std::size_t length = 0;              // how many numbers it has, if there are lists
    std::optional<std::size_t> table{};  // if all of them are columns of this table

    bool is_list() const { return !lists.empty(); }
};
using Found = std::expected<Part, Problem>;

class ListCalculator {
  public:
    ListCalculator(const Values& values, expr::AngleMode angle_mode,
                   const WithIntegrals& with_integrals)
        : values_(values), angle_mode_(angle_mode), with_integrals_(with_integrals) {}

    // This is recursive, so each case has a function of its own: they need much more of the stack.
    Found part(const ExpressionPtr& e) {
        switch (e->kind) {
            case Kind::NamedList:
                return named_list(*e);
            case Kind::List:
                return list(*e);
            case Kind::Index:
                return index(*e);
            case Kind::Special:
                return takes_list(e->special->id) ? list_function(*e) : operation(e);
            case Kind::Derivative:
                return derivative_of(e);
            default:
                return e->parts.empty() ? Part{.expression = e} : operation(e);
        }
    }

    std::expected<WithoutLists, Problem> result(const Part& found) {
        WithoutLists result{.name = name_of(found)};
        if (!found.is_list()) {
            result.expression = found.expression;
            return result;
        }
        if (changes_with_x(found)) return result;
        const Expression& e = *found.expression;
        if (e.kind == Kind::Column &&
            lists_[index_of_list(e)].numbers->numbers.size() == found.length) {
            result.list = lists_[index_of_list(e)].numbers;
            return result;
        }
        auto numbers = numbers_of(found);
        if (!numbers) return std::unexpected(numbers.error());
        result.list = std::make_shared<const ListValues>(
            ListValues{.numbers = std::move(*numbers), .table = found.table});
        return result;
    }

    // What stats(L), histogram(L, f, 5) or boxplot(3, 5, 8) is about.
    std::expected<ListData, Problem> data(const Expression& e) {
        std::vector<Part> lists;
        std::vector<Part> single;
        for (const ExpressionPtr& inner : e.parts) {
            Found found = part(inner);
            if (!found) return std::unexpected(found.error());
            if (changes_with_x(*found)) {
                return wrong(*inner,
                             std::format("{} needs numbers that do not change with {}",
                                         e.special->name, changing_name(*found->expression)));
            }
            (found->is_list() ? lists : single).push_back(std::move(*found));
        }
        const bool bars = e.special->id == SpecialId::Histogram;
        if (lists.empty() && single.size() > 1 && !bars) {  // stats(3, 5, 8)
            Found list = list_of(e, single);
            if (!list) return std::unexpected(list.error());
            lists.push_back(std::move(*list));
            single.clear();
        }
        if (lists.empty()) return not_a_list(e);
        if (lists.size() > 2 || single.size() > (bars ? 1U : 0U)) {
            return wrong(e, bars ? "histogram takes a list and the width of a bar, as in "
                                   "histogram(L, 5)"
                                 : std::format("{} takes a list, or two: the second one says how "
                                               "often each number is there",
                                               e.special->name));
        }
        ListData data{.name = name_of(lists[0])};
        if (!single.empty()) {
            const auto width = value_of(single[0]);
            if (!width) return std::unexpected(width.error());
            data.width = *width;
        }
        Part rows = lists[0];
        if (lists.size() == 2) {
            const Found both = side_by_side(e, lists[0], lists[1]);
            if (!both) return std::unexpected(both.error());
            rows = *both;
            const auto counts = numbers_in_rows(lists[1], rows);
            if (!counts) return std::unexpected(counts.error());
            data.counts = *counts;
            if (const std::string problem = why_no_counts(*e.special, data.counts);
                !problem.empty()) {
                return wrong(e, problem);
            }
        }
        const auto numbers = numbers_in_rows(lists[0], rows);
        if (!numbers) return std::unexpected(numbers.error());
        data.numbers = *numbers;
        data.table = rows.table;
        data.rounding = rounding_of_sum(lists[0], rows, data.numbers, data.counts);
        return data;
    }

  private:
    // ---- Lists ----

    // A list, for the place of `at`.
    Part added(const Expression& at, List list) {
        const auto same = std::ranges::find_if(lists_, [&list](const List& other) {
            return list.numbers && other.numbers == list.numbers && other.name == list.name;
        });
        const auto k = static_cast<std::size_t>(same - lists_.begin());
        Part part{.expression = make(at, {.kind = Kind::Column,
                                          .value = -1 - static_cast<double>(k),
                                          .name = list.name}),
                  .lists = {k},
                  .length = list.numbers ? list.numbers->numbers.size() : list.items.size()};
        if (list.numbers) part.table = list.numbers->table;
        if (same == lists_.end()) lists_.push_back(std::move(list));
        return part;
    }
    Part added(const Expression& at, std::vector<double> numbers) {
        return added(at, List{.numbers = std::make_shared<const ListValues>(
                                  ListValues{.numbers = std::move(numbers)})});
    }

    Found named_list(const Expression& e) {
        const ListPtr& numbers =
            is_column(e) ? values_.columns.at(column_code(e)) : values_.lists.at(e.name);
        return added(e, List{.name = shown_name(e.name), .numbers = numbers});
    }

    // [3, 5, 8], [1, ..., 10] or [x, x^2]
    Found list(const Expression& e) {
        if (std::ranges::contains(e.parts, Kind::Dots, &Expression::kind)) return range(e);
        std::vector<Part> items;
        for (const ExpressionPtr& item : e.parts) {
            Found found = part(item);
            if (!found) return found;
            items.push_back(std::move(*found));
        }
        return list_of(e, items);
    }

    Found list_of(const Expression& at, const std::vector<Part>& items) {
        const auto nested = std::ranges::find_if(items, &Part::is_list);
        if (nested != items.end()) {
            return wrong(*nested->expression, "A list cannot have another list in it yet");
        }
        if (std::ranges::any_of(items,
                                [](const Part& item) { return changes(*item.expression); })) {
            List list;
            for (const Part& item : items) list.items.push_back(item.expression);
            return added(at, std::move(list));
        }
        std::vector<double> numbers;
        for (const Part& item : items) {
            const auto value = value_of(item);
            if (!value) return std::unexpected(value.error());
            numbers.push_back(*value);
        }
        return added(at, std::move(numbers));
    }

    Found range(const Expression& e) {
        std::vector<double> numbers;
        std::size_t start = 0;  // the first number after those that the last ... stands for
        for (std::size_t k = 0; k < e.parts.size(); ++k) {
            const bool dots = e.parts[k]->kind == Kind::Dots;
            if (dots) ++k;
            const Found item = part(e.parts[k]);
            if (!item) return item;
            if (item->is_list()) return list_of(e, {*item});  // which says that it cannot be
            if (changes(*item->expression)) {
                return wrong(*e.parts[k], "The numbers of a list with ... cannot change with x");
            }
            const auto value = value_of(*item);
            if (!value) return std::unexpected(value.error());
            if (!dots) {
                numbers.push_back(*value);
                continue;
            }
            const std::string problem = go_on(numbers, start, *value);
            if (!problem.empty()) return wrong(e, problem);
            start = numbers.size();
        }
        return added(e, std::move(numbers));
    }

    // L[2], or L[2, 3], which is a list again. But if a is a number, a[b + c] is a product.
    Found index(const Expression& e) {
        const Found list = part(e.parts[0]);
        if (!list) return list;
        const Found place = part(e.parts[1]);
        if (!place) return place;
        if (!list->is_list()) {
            return together(make(e, {.kind = Kind::Multiply, .parts = e.parts}), {*list, *place});
        }
        if (changes_with_x(*place)) {
            return wrong(*e.parts[1], std::format("The number in [ ] cannot change with {}",
                                                  changing_name(*place->expression)));
        }
        std::vector<double> places;
        if (place->is_list()) {
            auto numbers = numbers_of(*place);
            if (!numbers) return std::unexpected(numbers.error());
            places = std::move(*numbers);
        } else {
            const auto value = value_of(*place);
            if (!value) return std::unexpected(value.error());
            places.push_back(*value);
        }
        std::vector<Part> chosen;
        for (const double number : places) {
            Found item = number_at(e, *list, number);
            if (!item) return item;
            chosen.push_back(std::move(*item));
        }
        return place->is_list() ? list_of(e, chosen) : chosen.front();
    }

    // The number of the list in this place, as L[2] gives it.
    Found number_at(const Expression& e, const Part& list, double place) {
        if (std::isnan(place)) return wrong(*e.parts[1], "This list has a gap");
        if (!(place >= 1) || std::trunc(place) != place) {
            return wrong(
                *e.parts[1],
                std::format("The number in [ ] has to be a whole number from 1, but it is {}",
                            shown_number(place)));
        }
        const std::string name = name_of(list);
        const std::string shown = name.empty() ? "The list" : name;
        const std::size_t length = last_row(list);
        if (place > static_cast<double>(length)) {
            return wrong(*e.parts[1], std::format("{} has {}, so there is no number {}", shown,
                                                  count_of_numbers(length), shown_number(place)));
        }
        const std::size_t row = static_cast<std::size_t>(place) - 1;
        if (!has_number(list, row)) {
            return wrong(*e.parts[1], std::format("{} has no number in row {}", shown, row + 1));
        }
        const ExpressionPtr number = at_row(list.expression, row);
        if (changes(*number)) return Part{.expression = number};
        const auto value = value_of({.expression = number});
        if (!value) return std::unexpected(value.error());
        return Part{.expression = make(e, {.value = *value})};
    }

    // ---- Operations ----

    Found operation(const ExpressionPtr& e) {
        std::vector<Part> parts;
        for (std::size_t k = 0; k < count_of_parts(*e); ++k) {
            Found found = part(e->parts[k]);
            if (!found) return found;
            parts.push_back(std::move(*found));
        }
        if (e->kind == Kind::Integral && std::ranges::any_of(parts, &Part::is_list)) {
            return wrong(*e, "An integral cannot have a list in it yet");
        }
        return together(e, parts);
    }

    // `e` with `parts` in the place of its own. If some of them are lists, it is calculated once
    // for each row of numbers.
    Found together(const ExpressionPtr& e, const std::vector<Part>& parts) const {
        Part whole;
        std::size_t next = 0;
        whole.expression = with_parts(
            e, parts.size(), [&](const ExpressionPtr&) { return parts[next++].expression; });
        for (const Part& part : parts) {
            if (!part.is_list()) continue;
            if (!whole.is_list()) {
                whole.lists = part.lists;
                whole.length = part.length;
                whole.table = part.table;
                continue;
            }
            if (!whole.table || whole.table != part.table) {
                const std::size_t length = last_row(part);
                if (length != last_row(whole)) return wrong(*e, different_lengths(whole, part));
                whole.length = length;
                whole.table.reset();
            }
            for (const std::size_t k : part.lists) {
                if (!std::ranges::contains(whole.lists, k)) whole.lists.push_back(k);
            }
        }
        return whole;
    }

    std::string different_lengths(const Part& first, const Part& second) const {
        const std::string name = name_of(first);
        const std::string other = name_of(second);
        const std::size_t length = last_row(first);
        const std::size_t other_length = last_row(second);
        if (name.empty() && other.empty()) {
            return std::format("One list has {}, but the other one has {}",
                               count_of_numbers(length), other_length);
        }
        if (name.empty() || name == other) {
            return std::format("{} has {}, but the other list has {}", other,
                               count_of_numbers(other_length), length);
        }
        return std::format("{} has {}, but {} has {}", name, count_of_numbers(length),
                           other.empty() ? "the other list" : other, other_length);
    }

    std::string name_of(const Part& part) const {
        for (const std::size_t k : part.lists) {
            if (!lists_[k].name.empty()) return lists_[k].name;
        }
        return "";
    }

    bool has_number(const Part& part, std::size_t row) const {
        return std::ranges::all_of(part.lists, [&](std::size_t k) { return lists_[k].has(row); });
    }

    // How many rows there are down to the last one with a number.
    std::size_t last_row(const Part& part) const {
        std::size_t rows = part.length;
        while (rows > 0 && !has_number(part, rows - 1)) --rows;
        return rows;
    }

    // What the rules for lists do not know, as max(L x)'. Written out it is max(3x, 5x, 8x)', and
    // that is known. The derivative of a list such as (L x)[2, 1] has that of each number.
    Found derivative_of(const ExpressionPtr& e) {
        if (!has_lists(*e->parts[0])) return Part{.expression = e};
        const Found inside = part(e->parts[0]);
        if (!inside) return inside;
        const std::size_t count = inside->is_list() ? last_row(*inside) : 1;
        std::vector<Part> slopes;
        for (std::size_t row = 0; row < count; ++row) {
            ExpressionPtr slope = inside->expression;
            if (inside->is_list()) slope = has_number(*inside, row) ? at_row(slope, row) : nullptr;
            for (std::size_t order = 0; order < e->name.size() && slope; ++order) {
                slope = derivative_in_domain(slope, angle_mode_).value_or(nullptr);
            }
            if (!slope || has_derivative(*slope)) {
                return wrong(*e, "This derivative cannot be calculated yet");
            }
            slopes.push_back(Part{.expression = slope});
        }
        return inside->is_list() ? list_of(*e, slopes) : slopes.front();
    }

    // ---- Numbers ----

    bool changes_with_x(const Part& part) const { return has_changes(*part.expression); }
    bool has_changes(const Expression& e) const {
        if (e.kind == Kind::Parameter) return true;
        if (e.kind == Kind::Column) return e.value >= 0 || !lists_[index_of_list(e)].numbers;
        if (e.kind == Kind::Integral) return has_changes(*e.parts[1]) || has_changes(*e.parts[2]);
        const std::span parts = std::span(e.parts).first(count_of_parts(e));
        return std::ranges::any_of(
            parts, [this](const ExpressionPtr& part) { return has_changes(*part); });
    }

    // The value of a part that is a single number and does not change.
    std::expected<double, Problem> value_of(const Part& part) const {
        if (part.expression->kind == Kind::Number) return part.expression->value;
        const auto ready = with_integrals_(part.expression);
        if (!ready) return std::unexpected(ready.error());
        const Prepared prepared = measure(*ready);
        const auto value = evaluate(prepared, angle_mode_);
        if (!value) return std::unexpected(why_no_value(prepared, angle_mode_));
        return *value;
    }

    // The numbers of a list that does not change, and NaN for a row without one.
    std::expected<std::vector<double>, Problem> numbers_of(const Part& part) const {
        const auto ready = with_integrals_(part.expression);
        if (!ready) return std::unexpected(ready.error());
        const Prepared prepared = measure(with_rows(*ready, part));
        if (prepared.steps * part.length > kMostSteps) return wrong(*part.expression, kTooLong);
        std::vector<double> numbers(part.length, kNoNumber);
        std::vector<double> row(part.lists.size());
        for (std::size_t i = 0; i < part.length; ++i) {
            if (!has_number(part, i)) continue;
            for (std::size_t k = 0; k < row.size(); ++k) {
                row[k] = lists_[part.lists[k]].numbers->numbers[i];
            }
            const auto value = evaluate(prepared, angle_mode_, 0, row);
            if (!value) {
                return std::unexpected(why_no_value(measure(at_row(*ready, i)), angle_mode_));
            }
            numbers[i] = *value;
        }
        return numbers;
    }

    // The expression, where the lists are the columns of the rows that evaluate() gets.
    static ExpressionPtr with_rows(const ExpressionPtr& e, const Part& part) {
        if (e->kind == Kind::Column) {
            const auto k = std::ranges::find(part.lists, index_of_list(*e)) - part.lists.begin();
            return make(*e, {.kind = Kind::Column, .value = static_cast<double>(k)});
        }
        return with_parts(e, count_of_parts(*e),
                          [&part](const ExpressionPtr& inner) { return with_rows(inner, part); });
    }

    // The expression, with the number in this row in the place of each list.
    ExpressionPtr at_row(const ExpressionPtr& e, std::size_t row) const {
        if (e->kind == Kind::Column && e->value < 0) {
            const List& list = lists_[index_of_list(*e)];
            if (!list.numbers) return list.items[row];
            return number_of_list(*e, list.name, row, list.numbers->numbers[row]);
        }
        return with_parts(e, count_of_parts(*e),
                          [this, row](const ExpressionPtr& inner) { return at_row(inner, row); });
    }

    // ---- Functions of lists ----

    // mean(L), mean(3, 5, 8), or mean(x, f), where f says how often each number is there
    Found list_function(const Expression& e) {
        const SpecialFunction& function = *e.special;
        if (is_whole_line(function.id)) {
            return wrong(e, std::format("{}( ) needs a line of its own", function.name));
        }
        std::vector<Part> parts;
        for (const ExpressionPtr& inner : e.parts) {
            Found found = part(inner);
            if (!found) return found;
            parts.push_back(std::move(*found));
        }
        const bool several = parts.size() > 1;
        if (several && (function.id == SpecialId::Least || function.id == SpecialId::Greatest)) {
            return least_or_greatest(e, parts);
        }
        const auto lists = std::ranges::count_if(parts, &Part::is_list);
        if (function.id == SpecialId::Cross) return cross(e, parts[0], parts[1]);
        if (function.id == SpecialId::Dot) {
            return lists == 2 ? part(with_sum(e)) : wrong(e, what_it_takes(function));
        }
        if (function.id == SpecialId::Norm && lists == 1 && !several) return part(with_sum(e));
        if (lists == 0 && !several) return not_a_list(e);
        if (lists == 0) {
            if (function.id == SpecialId::Norm) return part(with_sum(e));  // norm(3, 4)
            Found list = list_of(e, parts);
            return list ? of_list(e, *list) : list;
        }
        if (!several) return of_list(e, parts[0]);
        if (function.id == SpecialId::Product || function.id == SpecialId::Norm) {
            return wrong(e, std::format("{} takes only one list", function.name));
        }
        if (parts.size() > 2 || !parts[0].is_list() || !parts[1].is_list()) {
            return wrong(e, std::format("{} takes a list, or two: the second one says how often "
                                        "each number is there",
                                        function.name));
        }
        return of_list(e, parts[0], &parts[1]);
    }

    // The vector that is at right angles to two others
    Found cross(const Expression& e, const Part& u, const Part& v) {
        if (!u.is_list() || !v.is_list()) return wrong(e, what_it_takes(*e.special));
        for (const Part* const list : {&u, &v}) {
            const std::size_t length = last_row(*list);
            if (length == 3) continue;
            const std::string name = name_of(*list);
            return wrong(e, std::format("cross takes two lists of 3 numbers, but {} has {}",
                                        name.empty() ? "one" : name, length));
        }
        std::vector<Part> numbers;
        const auto times = [&](std::size_t i, std::size_t j) {
            return make(e, {.kind = Kind::Multiply,
                            .parts = {at_row(u.expression, i), at_row(v.expression, j)}});
        };
        for (const std::size_t i : {0U, 1U, 2U}) {
            const std::size_t j = (i + 1) % 3;
            const std::size_t k = (i + 2) % 3;
            numbers.push_back(Part{.expression = make(e, {.kind = Kind::Subtract,
                                                          .parts = {times(j, k), times(k, j)}})});
        }
        return list_of(e, numbers);
    }

    static std::unexpected<Problem> not_a_list(const Expression& e) {
        const Expression& only = *e.parts[0];
        std::string message = what_it_takes(*e.special);
        if (only.kind == Kind::Variable) {
            message = std::format("{} is a single number, but {}", shown_name(only.name), message);
        }
        return wrong(e, message);
    }

    // The larger one of two numbers after the other: max(a, max(b, c)). If there is a list among
    // them, once for each of its numbers.
    Found least_or_greatest(const Expression& e, std::span<const Part> parts) {
        if (parts.size() == 1) return parts.front();
        const std::size_t half = parts.size() / 2;
        const Found first = least_or_greatest(e, parts.first(half));
        if (!first) return first;
        const Found second = least_or_greatest(e, parts.subspan(half));
        if (!second) return second;
        return together(make(e, {.kind = Kind::Special,
                                 .special = e.special,
                                 .parts = {first->expression, second->expression}}),
                        {*first, *second});
    }

    Found of_list(const Expression& e, const Part& list, const Part* counts = nullptr) {
        Part rows = list;
        if (counts != nullptr) {
            const Found both = side_by_side(e, list, *counts);
            if (!both) return both;
            rows = *both;
        }
        if (changes_with_x(rows)) return written_out(e, list, counts, rows);

        const auto numbers = numbers_in_rows(list, rows);
        if (!numbers) return std::unexpected(numbers.error());
        std::vector<double> how_often;
        if (counts != nullptr) {
            const auto found = numbers_in_rows(*counts, rows);
            if (!found) return std::unexpected(found.error());
            how_often = *found;
        }
        const std::string name = name_of(list);
        if (e.special->id == SpecialId::Mode) return mode(e, *numbers, how_often, name);
        const auto value = value_of_list(*e.special, *numbers, how_often, name);
        if (!value) return wrong(e, value.error());
        const bool sum = e.special->id == SpecialId::Sum || e.special->id == SpecialId::Average;
        if (sum && std::fabs(stats::sum(*numbers, how_often)) <=
                       rounding_of_sum(list, rows, *numbers, how_often)) {
            return Part{.expression = make(e, {.value = 0})};
        }
        return Part{.expression = make(e, {.value = *value})};
    }

    // ---- Rounding ----

    // How much the sum of these numbers of `list` can have changed because each of them is rounded.
    // That only matters if they are almost all of the sum, as in sum(v - mean(v)); else it is 0.
    double rounding_of_sum(const Part& list, const Part& rows, const std::vector<double>& numbers,
                           const std::vector<double>& counts) const {
        double size = 0;
        for (std::size_t k = 0; k < numbers.size(); ++k) {
            size += std::fabs(numbers[k]) * (counts.empty() ? 1 : counts[k]);
        }
        constexpr double kMuch = 1e-6;
        if (std::fabs(stats::sum(numbers, counts)) > kMuch * size) return 0;
        const auto ready = with_integrals_(list.expression);
        if (!ready) return 0;
        double all = 0;
        std::size_t k = 0;
        for (std::size_t i = 0; i < rows.length; ++i) {
            if (!has_number(rows, i)) continue;
            all += rounding_of(at_row(*ready, i)) * (counts.empty() ? 1 : counts[k]);
            ++k;
        }
        return all;
    }
    // The same for one number, whose parts are rounded too: for 7.2 - 6.02 it is as much as for 7.2
    // and 6.02.
    double rounding_of(const ExpressionPtr& e) const {
        const auto size = [this](const ExpressionPtr& part) {
            const auto value = value_of({.expression = part});
            return value ? std::fabs(*value) : 0;
        };
        const double value = size(e);
        const bool exact = e->kind == Kind::Number && std::trunc(value) == value;
        const double own = exact ? 0 : value * std::numeric_limits<double>::epsilon() / 2;
        switch (e->kind) {
            case Kind::Add:
            case Kind::Subtract:
                return own + rounding_of(e->parts[0]) + rounding_of(e->parts[1]);
            case Kind::Negate:
                return rounding_of(e->parts[0]);
            case Kind::Multiply:
                return own + size(e->parts[1]) * rounding_of(e->parts[0]) +
                       size(e->parts[0]) * rounding_of(e->parts[1]);
            case Kind::Divide:
                return own + (rounding_of(e->parts[0]) + value * rounding_of(e->parts[1])) /
                                 size(e->parts[1]);
            default:
                return own;
        }
    }

    // Two lists of the same length.
    Found side_by_side(const Expression& e, const Part& first, const Part& second) const {
        return together(
            make(e, {.kind = Kind::Multiply, .parts = {first.expression, second.expression}}),
            {first, second});
    }

    // The numbers of `part` in the rows that have a number in all of the lists of `rows`.
    std::expected<std::vector<double>, Problem> numbers_in_rows(const Part& part,
                                                                const Part& rows) const {
        auto numbers = numbers_of(part);
        if (!numbers) return numbers;
        std::vector<double> found;
        for (std::size_t i = 0; i < rows.length; ++i) {
            if (has_number(rows, i)) found.push_back((*numbers)[i]);
        }
        return found;
    }

    Found mode(const Expression& e, const std::vector<double>& numbers,
               const std::vector<double>& counts, const std::string& name) {
        const auto first = value_of_list(*e.special, numbers, counts, name);
        if (!first) return wrong(e, first.error());
        const std::vector<double> all = stats::modes(numbers, counts);
        if (all.size() == 1) return Part{.expression = make(e, {.value = *first})};
        return added(e, all);
    }

    // sum((L - x)^2) as (3 - x)^2 + (5 - x)^2 + (8 - x)^2: a list with numbers that change with x
    // is no list any more then.
    Found written_out(const Expression& e, const Part& list, const Part* counts, const Part& rows) {
        const std::size_t each = measure(list.expression).steps + 2 +
                                 (counts != nullptr ? 2 * measure(counts->expression).steps : 0);
        if (each * rows.length > kMaxSteps) return wrong(e, kTooLong);
        std::vector<ExpressionPtr> items;
        std::vector<ExpressionPtr> weights;
        for (std::size_t i = 0; i < rows.length; ++i) {
            if (!has_number(rows, i)) continue;
            items.push_back(at_row(list.expression, i));
            if (counts == nullptr) continue;
            weights.push_back(at_row(counts->expression, i));
            items.back() =
                make(e, {.kind = Kind::Multiply, .parts = {items.back(), weights.back()}});
        }
        if (items.empty()) return wrong(e, "There are no numbers in this list");
        const auto all = [&e](const std::vector<ExpressionPtr>& parts, const Expression& with) {
            return Part{.expression = chained(e, parts, with)};
        };
        const Expression plus{.kind = Kind::Add};
        const Part number =
            weights.empty()
                ? Part{.expression = make(e, {.value = static_cast<double>(items.size())})}
                : all(weights, plus);
        switch (e.special->id) {
            case SpecialId::Count:
                return number;
            case SpecialId::Sum:
                return all(items, plus);
            case SpecialId::Average:
                return Part{.expression = make(
                                e, {.kind = Kind::Divide,
                                    .parts = {all(items, plus).expression, number.expression}})};
            case SpecialId::Product:
                return all(items, {.kind = Kind::Multiply});
            case SpecialId::Least:
            case SpecialId::Greatest:
                return all(items, {.kind = Kind::Special, .special = e.special});
            default:
                return wrong(e, std::format("{} of a list with {} in it cannot be calculated yet",
                                            e.special->name, changing_name(*rows.expression)));
        }
    }

    // a + b + c + d as (a + b) + (c + d), so that no part is deep inside the others.
    static ExpressionPtr chained(const Expression& at, std::span<const ExpressionPtr> parts,
                                 const Expression& with) {
        if (parts.size() == 1) return parts.front();
        const std::size_t half = parts.size() / 2;
        Expression both = with;
        both.parts = {chained(at, parts.first(half), with), chained(at, parts.subspan(half), with)};
        return make(at, std::move(both));
    }

    // What the numbers of a list change with: "x", or "a" for a letter of a fit.
    std::string changing_name(const Expression& e) const {
        if (e.kind == Kind::Parameter) return shown_name(e.name);
        if (e.kind == Kind::Column && e.value >= 0) return shown_name(e.name);
        if (e.kind == Kind::Column) {
            for (const ExpressionPtr& item : lists_[index_of_list(e)].items) {
                if (const std::string name = changing_name(*item); !name.empty()) return name;
            }
            return "";
        }
        for (const ExpressionPtr& part : e.parts) {
            if (const std::string name = changing_name(*part); !name.empty()) return name;
        }
        return "";
    }

    const Values& values_;
    expr::AngleMode angle_mode_;
    const WithIntegrals& with_integrals_;
    std::vector<List> lists_{};
};

}  // namespace

ValueKind value_kind(const Expression& e, const Values* values) {
    using enum ValueKind;
    const auto of_name = [values](std::string_view name) {
        if (values == nullptr) return Number;
        if (values->lists.contains(name)) return List;
        return values->matrices.contains(name) ? Matrix : Number;
    };
    const auto of_part = [&](std::size_t k) { return value_kind(*e.parts[k], values); };
    ValueKind most = Number;  // of the parts
    switch (e.kind) {
        case Kind::NamedList:
            return List;
        case Kind::NamedMatrix:
            return Matrix;
        case Kind::Variable:
            return of_name(e.name);
        case Kind::Ans:
            return of_name(kAns);
        case Kind::Integral:
            return Number;
        case Kind::Call:
        case Kind::Derivative:
            return of_part(0);
        case Kind::Index: {
            const ValueKind place = of_part(1);
            if (of_part(0) != Matrix || place == Matrix) return place;  // L[2, 3] is a list
            return place == List ? Number : List;                       // A[1, 2], and the row A[1]
        }
        case Kind::Special: {
            const SpecialId id = e.special->id;
            if (id == SpecialId::Identity || id == SpecialId::RowReduced) return Matrix;
            if (id == SpecialId::Transposed) return of_part(0) == Number ? Number : Matrix;
            if (id == SpecialId::Cross) return List;
            const bool each =
                (id == SpecialId::Least || id == SpecialId::Greatest) && e.parts.size() > 1;
            if (id == SpecialId::Determinant || (takes_list(id) && !each)) return Number;
            break;
        }
        default:
            break;
    }
    bool has_list = false;
    for (std::size_t k = 0; k < e.parts.size(); ++k) {
        const ValueKind part = of_part(k);
        has_list = has_list || part == List;
        most = std::max(most, part);
    }
    if (e.kind == Kind::List) return most == Number ? List : Matrix;  // the parts are its rows
    if (most != Matrix) return most;
    if (e.kind == Kind::Builtin) return Number;  // |A|
    return e.kind == Kind::Multiply && has_list ? List : Matrix;
}

bool is_list(const Expression& e, const Values* values) {
    return value_kind(e, values) == ValueKind::List;
}

ExpressionPtr with_sum(const Expression& e) {
    const SpecialFunction* const sum = &special(SpecialId::Sum);
    if (e.special->id == SpecialId::Dot) {
        const ExpressionPtr products = make(e, {.kind = Kind::Multiply, .parts = e.parts});
        return make(e, {.kind = Kind::Special, .special = sum, .parts = {products}});
    }
    // norm(3, 4) is that of [3, 4].
    const ExpressionPtr list =
        e.parts.size() == 1 ? e.parts[0] : make(e, {.kind = Kind::List, .parts = e.parts});
    const ExpressionPtr two = make(e, {.value = 2, .name = "2"});
    const ExpressionPtr squares = make(e, {.kind = Kind::Power, .parts = {list, two}});
    return make(e,
                {.kind = Kind::Builtin,
                 .builtin = expr::find_builtin("sqrt"),
                 .parts = {make(e, {.kind = Kind::Special, .special = sum, .parts = {squares}})}});
}

bool has_lists(const Expression& e) {
    if (e.kind == Kind::NamedList || e.kind == Kind::List || e.kind == Kind::Index) return true;
    if (e.kind == Kind::Special && takes_list(e.special->id) && !is_min_or_max(e)) return true;
    const std::span parts = std::span(e.parts).first(count_of_parts(e));
    return std::ranges::any_of(parts, [](const ExpressionPtr& part) { return has_lists(*part); });
}

ExpressionPtr with_products(const ExpressionPtr& e, const Values& values) {
    const ExpressionPtr changed =
        with_parts(e, count_of_parts(*e),
                   [&values](const ExpressionPtr& part) { return with_products(part, values); });
    if (e->kind == Kind::Index) {
        if (value_kind(*changed->parts[0], &values) != ValueKind::Number) return changed;
        return make(*e, {.kind = Kind::Multiply, .parts = changed->parts});
    }
    const bool power = e->kind == Kind::Power;
    const bool factorial = e->kind == Kind::Special && e->special->id == SpecialId::Factorial;
    if (!power && !factorial) return changed;
    // As with ( ), a[x - 1]^2 is a · (x - 1)^2, and 2^a[3] is 2^a · 3; but (a[3])^2 is (a · 3)^2.
    const auto is_product_now = [&](std::size_t k) {
        return e->parts[k]->kind != Kind::Multiply && changed->parts[k]->kind == Kind::Multiply;
    };
    Expression inner = *changed;
    ExpressionPtr before;
    ExpressionPtr behind;
    if (is_product_now(0) && e->parts[0]->from == e->from) {
        before = changed->parts[0]->parts[0];
        inner.parts[0] = changed->parts[0]->parts[1];
    }
    if (power && is_product_now(1) && e->parts[1]->to == e->to) {
        behind = changed->parts[1]->parts[1];
        inner.parts[1] = changed->parts[1]->parts[0];
    }
    if (!before && !behind) return changed;
    ExpressionPtr result = make(*e, std::move(inner));
    if (before) result = make(*e, {.kind = Kind::Multiply, .parts = {before, result}});
    if (behind) result = make(*e, {.kind = Kind::Multiply, .parts = {result, behind}});
    return result;
}

std::expected<WithoutLists, Problem> without_lists(const ExpressionPtr& prepared,
                                                   const Values& values, expr::AngleMode angle_mode,
                                                   const WithIntegrals& with_integrals) {
    ListCalculator calculator(values, angle_mode, with_integrals);
    const Found found = calculator.part(prepared);
    if (!found) return std::unexpected(found.error());
    return calculator.result(*found);
}

std::expected<ListData, Problem> data_of(const Expression& prepared, const Values& values,
                                         expr::AngleMode angle_mode,
                                         const WithIntegrals& with_integrals) {
    return ListCalculator(values, angle_mode, with_integrals).data(prepared);
}

std::expected<double, std::string> value_of_list(const SpecialFunction& function,
                                                 const std::vector<double>& numbers,
                                                 const std::vector<double>& counts,
                                                 const std::string& name) {
    if (std::string problem = why_no_counts(function, counts); !problem.empty()) {
        return std::unexpected(std::move(problem));
    }
    const double count = stats::count(numbers, counts);
    const auto large_or = [](double value) -> std::expected<double, std::string> {
        if (std::isfinite(value)) return value == 0 ? 0 : value;  // never -0
        return std::unexpected(std::string(kTooLarge));
    };
    // These have a value for no numbers too.
    if (function.id == SpecialId::Count) return large_or(count);
    if (function.id == SpecialId::Sum) return large_or(stats::sum(numbers, counts));
    if (function.id == SpecialId::Product) return large_or(stats::product(numbers));
    if (!(count > 0)) {
        return std::unexpected((name.empty() ? "This list" : name) + " has no numbers");
    }
    const auto spread = [&](stats::Of of, bool root) -> std::expected<double, std::string> {
        const auto variance = stats::variance(numbers, counts, of);
        if (variance) return large_or(root ? std::sqrt(*variance) : *variance);
        return std::unexpected(
            std::format("{} needs two numbers or more. For all of a population, use {}p",
                        function.name, function.name));
    };
    switch (function.id) {
        case SpecialId::Average:
            return large_or(*stats::mean(numbers, counts));
        case SpecialId::Median:
            return large_or(stats::quartiles(numbers, counts)->median);
        case SpecialId::Least:
            return large_or(stats::quartiles(numbers, counts)->least);
        case SpecialId::Greatest:
            return large_or(stats::quartiles(numbers, counts)->greatest);
        case SpecialId::LowerQuartile:
            return large_or(stats::quartiles(numbers, counts)->lower);
        case SpecialId::UpperQuartile:
            return large_or(stats::quartiles(numbers, counts)->upper);
        case SpecialId::SampleDeviation:
            return spread(stats::Of::Sample, true);
        case SpecialId::PopulationDeviation:
            return spread(stats::Of::Population, true);
        case SpecialId::SampleVariance:
            return spread(stats::Of::Sample, false);
        case SpecialId::PopulationVariance:
            return spread(stats::Of::Population, false);
        default: {  // Mode
            const std::vector<double> found = stats::modes(numbers, counts);
            const auto is_mode = [&found](double number) {
                const auto near = std::ranges::lower_bound(found, number);
                return (near != found.end() && stats::is_same(*near, number)) ||
                       (near != found.begin() && stats::is_same(*std::prev(near), number));
            };
            if (found.size() == 1 || !std::ranges::all_of(numbers, is_mode)) {
                return large_or(found.front());
            }
            return std::unexpected("No number is there more often than the others");
        }
    }
}

}  // namespace calc::sheet

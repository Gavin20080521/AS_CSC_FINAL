#include "calc/sheet/table.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <iterator>
#include <utility>

#include "calc/expr/display.hpp"
#include "calc/expr/number.hpp"
#include "calc/expr/utf8.hpp"
#include "calc/sheet/derivative.hpp"
#include "calc/sheet/exact.hpp"
#include "calc/sheet/reader.hpp"
#include "names.hpp"
#include "table_maker.hpp"

namespace calc::sheet {
namespace {

constexpr double kNone = std::numeric_limits<double>::quiet_NaN();
constexpr std::string_view kMinus = "−";

bool is_digit(char c) { return c >= '0' && c <= '9'; }

// "-2.5" for "−2.5" and "2.5" for "+2.5", if the text can be such a number; or else "".
std::string plain_digits(std::string_view text) {
    std::string digits;
    if (text.starts_with(kMinus)) {
        digits = "-";
        text.remove_prefix(kMinus.size());
    } else if (text.starts_with('+')) {
        text.remove_prefix(1);
        if (text.starts_with('-')) return "";
    }
    const bool plain = !text.empty() && std::ranges::all_of(text, [](char c) {
        return is_digit(c) || c == '.' || c == '-' || c == '+' || c == 'e' || c == 'E';
    });
    return plain ? digits.append(text) : "";
}

std::string with_real_minus(std::string_view digits) {
    return digits.starts_with('-') ? std::string(kMinus).append(digits.substr(1))
                                   : std::string(digits);
}

// The digits raised: ⁻⁵ for -5.
std::string raised(std::string_view digits) {
    constexpr std::string_view kRaised[] = {"⁰", "¹", "²", "³", "⁴", "⁵", "⁶", "⁷", "⁸", "⁹"};
    std::string text;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (digits[i] == '-') {
            text += "⁻";
        } else if (is_digit(digits[i])) {
            text += kRaised[digits[i] - '0'];
        }
    }
    return text;
}

// "1.5e-7" as "1.5×10⁻⁷". Others stay as they are.
std::string with_power_of_ten(std::string_view digits) {
    const std::size_t e = digits.find_first_of("eE");
    if (e == std::string_view::npos) return with_real_minus(digits);
    const std::string_view before = digits.substr(0, e);
    return with_real_minus(before) + "×10" + raised(digits.substr(e + 1));
}

std::size_t characters(std::string_view text) {
    return static_cast<std::size_t>(
        std::ranges::count_if(text, [](char c) { return (c & 0xC0) != 0x80; }));
}

// How many characters are from the decimal point on, or from the × of 1×10⁵ on.
std::size_t from_point_on(std::string_view text) {
    const std::size_t end = std::min(text.find('.'), text.find("×"));
    return end == std::string_view::npos ? 0 : characters(text.substr(end));
}

// Whether a decimal with at most 10 digits is the number, but for what a double cannot hold.
bool is_shown_exactly(double value, const std::string& shown) {
    return std::fabs(std::strtod(shown.c_str(), nullptr) - value) <= 1e-14 * std::fabs(value);
}

ExpressionPtr number_expression(double value, std::string digits) {
    const bool negative = digits.starts_with('-');
    if (negative) digits.erase(0, 1);
    auto number = std::make_shared<const Expression>(
        Expression{.value = std::fabs(value), .name = std::move(digits)});
    if (!negative) return number;
    return std::make_shared<const Expression>(
        Expression{.kind = Kind::Negate, .parts = {std::move(number)}});
}

}  // namespace

std::string_view trimmed_cell(std::string_view text) {
    constexpr std::string_view kSpaces[] = {" ", "\t", "\r", "\u00A0", "\u202F", "\u3000"};
    for (bool found = true; found;) {
        found = false;
        for (const std::string_view space : kSpaces) {
            if (text.starts_with(space)) {
                text.remove_prefix(space.size());
                found = true;
            }
            if (text.ends_with(space)) {
                text.remove_suffix(space.size());
                found = true;
            }
        }
    }
    return text;
}

std::optional<double> plain_number(std::string_view cell) {
    const std::string digits = plain_digits(cell);
    return digits.empty() ? std::nullopt : expr::parse_exact(digits);
}

// ---- As it is typed ----

TypedTable::TypedTable(std::vector<TypedColumn> columns, std::optional<TypedSteps> steps)
    : columns_(std::move(columns)), steps_(std::move(steps)) {
    if (columns_.size() > kMaxTableColumns) columns_.resize(kMaxTableColumns);
    if (steps_ && !columns_.empty()) columns_.front().cells.clear();
    for (TypedColumn& column : columns_) {
        std::vector<std::string>& cells = column.cells;
        if (cells.size() > kMaxTableRows) cells.resize(kMaxTableRows);
        while (!cells.empty() && trimmed_cell(cells.back()).empty()) cells.pop_back();
        rows_ = std::max(rows_, cells.size());
        has_cells_.push_back(!cells.empty());
    }
    for (const TypedColumn& column : columns_) {
        std::vector<double> numbers(rows_, kNone);
        std::vector<std::size_t> others;
        for (std::size_t row = 0; row < column.cells.size(); ++row) {
            const std::string_view text = trimmed_cell(column.cells[row]);
            if (text.empty()) continue;
            if (const std::optional<double> number = plain_number(text)) {
                numbers[row] = *number;
            } else {
                others.push_back(row);
            }
        }
        numbers_.push_back(std::move(numbers));
        others_.push_back(std::move(others));
    }
}

std::string_view TypedTable::cell(std::size_t column, std::size_t row) const {
    const std::vector<std::string>& cells = columns_[column].cells;
    return row < cells.size() ? trimmed_cell(cells[row]) : std::string_view();
}

// ---- In a sheet ----

TableMaker::TableMaker(const PlacedTable& placed, expr::AngleMode angle_mode) {
    table_.line_ = placed.line;
    table_.angle_mode_ = angle_mode;
    table_.typed_ = placed.typed;
    table_.rows_ = placed.typed->rows();
    table_.columns_.resize(placed.typed->columns().size());
    table_.sources_.resize(placed.typed->columns().size());
}

void TableMaker::set_steps(std::vector<double> values) {
    table_.rows_ = std::max(table_.rows_, values.size());
    values.resize(table_.rows_, kNone);
    source(0).values = std::move(values);
}

void TableMaker::find_plotted() {
    // The typed columns that each one comes from.
    std::vector<std::set<std::size_t>> origins(table_.columns_.size());
    const auto find = [&](const auto& self, std::size_t column) -> const std::set<std::size_t>& {
        std::set<std::size_t>& found = origins[column];
        if (!found.empty()) return found;
        if (table_.columns_[column].kind != ColumnKind::Calculated) return found = {column};
        for (const std::size_t used : table_.sources_[column].uses) {
            const std::set<std::size_t> inner = self(self, used);
            found.insert(inner.begin(), inner.end());
        }
        return found;
    };
    for (std::size_t c = 1; c < table_.columns_.size(); ++c) {
        Column& column = table_.columns_[c];
        const bool numbers = column.kind != ColumnKind::Words && column.problem.message.empty();
        column.plotted = numbers && !std::ranges::includes(find(find, 0), find(find, c));
    }
}

std::string Table::name_of(std::size_t column) const {
    const Column& of = columns_[column];
    return of.name.empty() ? text_on_one_row(of.formula) : shown_name(of.name);
}

std::vector<double> Table::row_of(const Source& source, std::size_t row) const {
    std::vector<double> numbers(columns_.size(), kNone);
    for (const std::size_t used : source.uses) numbers[used] = values(used)[row];
    return numbers;
}

std::span<const double> Table::values(std::size_t column) const {
    Source& source = sources_[column];
    if (source.values) return *source.values;
    if (columns_[column].kind != ColumnKind::Calculated) {
        const std::vector<double>& numbers = typed_->numbers(column);
        if (numbers.size() == rows_) return numbers;
        source.values = numbers;
        source.values->resize(rows_, kNone);
        return *source.values;
    }
    std::vector<double> found(rows_, kNone);
    if (source.prepared.expression) {
        std::vector<std::span<const double>> used(columns_.size());
        for (const std::size_t k : source.uses) used[k] = values(k);
        std::vector<double> numbers(columns_.size(), kNone);
        for (std::size_t row = 0; row < rows_; ++row) {
            bool complete = true;
            for (const std::size_t k : source.uses) {
                numbers[k] = used[k][row];
                complete = complete && !std::isnan(numbers[k]);
            }
            if (!complete) continue;
            found[row] =
                evaluate(source.prepared, angle_mode_, numbers[0], numbers).value_or(kNone);
        }
    }
    source.values = std::move(found);
    return *source.values;
}

CellKind Table::kind_of(std::size_t column, std::size_t row) const {
    if (row >= rows_) return CellKind::Empty;
    if (!std::isnan(values(column)[row])) return CellKind::Number;
    const Source& source = sources_[column];
    switch (columns_[column].kind) {
        case ColumnKind::Steps:
            return CellKind::Empty;
        case ColumnKind::Calculated: {
            const bool incomplete = std::ranges::any_of(source.uses, [&](std::size_t used) {
                return kind_of(used, row) == CellKind::Empty;
            });
            return incomplete || !source.prepared.expression ? CellKind::Empty : CellKind::NoValue;
        }
        case ColumnKind::Words:
        case ColumnKind::Typed:
            break;
    }
    if (typed_->cell(column, row).empty()) return CellKind::Empty;
    return source.words.contains(row) ? CellKind::Word : CellKind::Wrong;
}

Cell Table::cell(std::size_t column, std::size_t row) const {
    Cell cell{.kind = kind_of(column, row)};
    if (cell.kind == CellKind::Empty) return cell;
    if (cell.kind == CellKind::NoValue) {
        cell.text = "—";
        return cell;
    }
    if (cell.kind != CellKind::Number) {
        cell.text = typed_->cell(column, row);
        return cell;
    }
    cell.value = values(column)[row];
    const Source& source = sources_[column];
    switch (columns_[column].kind) {
        case ColumnKind::Calculated:
            cell.text = table_number(cell.value, places(column));
            break;
        case ColumnKind::Steps: {
            const auto exact = source.decimal ? std::nullopt : find_exact(cell.value);
            if (exact) {
                cell.text = exact_text(*exact, true);
                return cell;
            }
            cell.text = with_power_of_ten(expr::format_for_display(cell.value));
            break;
        }
        case ColumnKind::Words:
        case ColumnKind::Typed: {
            const auto other = source.expressions.find(row);
            if (other != source.expressions.end()) {
                cell.text = text_on_one_row(formula_of(*other->second));
                return cell;
            }
            cell.text = with_power_of_ten(plain_digits(typed_->cell(column, row)));
            break;
        }
    }
    cell.behind = from_point_on(cell.text);
    return cell;
}

int Table::places(std::size_t column) const {
    Source& source = sources_[column];
    if (!source.places) {
        double largest = 0;
        for (const double value : values(column)) {
            if (!std::isnan(value)) largest = std::max(largest, std::fabs(value));
        }
        // 7 digits of the largest number, and at least 3 behind the point.
        const int before = largest < 1 ? 0 : static_cast<int>(std::floor(std::log10(largest))) + 1;
        source.places = std::clamp(7 - before, 3, 7);
    }
    return *source.places;
}

Extent Table::extent(std::size_t column) const {
    constexpr std::size_t kLongestWord = 12;  // it can be cut off in a column of numbers
    Source& source = sources_[column];
    if (!source.extent) {
        Extent most;
        for (std::size_t row = 0; row < rows_; ++row) {
            const Cell found = cell(column, row);
            std::size_t before = characters(found.text) - found.behind;
            if (found.kind != CellKind::Number) before = std::min(before, kLongestWord);
            most.before = std::max(most.before, before);
            most.behind = std::max(most.behind, found.behind);
        }
        source.extent = most;
    }
    return *source.extent;
}

bool Table::is_decimal(std::size_t column, std::size_t row) const {
    const Source& source = sources_[column];
    if (source.decimal) return true;
    switch (columns_[column].kind) {
        case ColumnKind::Calculated:
            return std::ranges::any_of(
                source.uses, [this, row](std::size_t used) { return is_decimal(used, row); });
        case ColumnKind::Typed:
            if (source.expressions.contains(row)) return source.decimals.contains(row);
            return typed_->cell(column, row).find_first_of(".eE") != std::string_view::npos;
        case ColumnKind::Steps:
        case ColumnKind::Words:
            return false;
    }
    return false;  // not reached
}

ExpressionPtr Table::cell_expression(std::size_t column, std::size_t row) const {
    const double value = values(column)[row];
    const Source& source = sources_[column];
    switch (columns_[column].kind) {
        case ColumnKind::Typed:
        case ColumnKind::Words: {
            const auto other = source.expressions.find(row);
            if (other != source.expressions.end()) return other->second;
            return number_expression(value, plain_digits(typed_->cell(column, row)));
        }
        case ColumnKind::Steps:
            if (!source.decimal) {
                if (const std::optional<ExactNumber> exact = find_exact(value)) {
                    const Tokens tokens = tokenize(exact_input(*exact));
                    if (const auto read = read_expression(tokens.tokens, {}, "")) return *read;
                }
            }
            break;
        case ColumnKind::Calculated:
            break;
    }
    return number_expression(value, expr::format_for_display(value));
}

// The formula of a calculated column, with what is in the row in the place of the columns.
ExpressionPtr Table::with_cells(const ExpressionPtr& e, std::size_t row) const {
    if (e->kind == Kind::Parameter) return cell_expression(0, row);
    if (e->kind == Kind::Variable) {
        const auto column = places_.find(e->name);
        return column == places_.end() ? e : cell_expression(column->second, row);
    }
    Expression copy = *e;
    for (ExpressionPtr& part : copy.parts) part = with_cells(part, row);
    return std::make_shared<const Expression>(std::move(copy));
}

CellDetail Table::detail(std::size_t column, std::size_t row) const {
    CellDetail detail;
    const CellKind kind = kind_of(column, row);
    const Source& source = sources_[column];
    const bool calculated = columns_[column].kind == ColumnKind::Calculated;
    if (kind == CellKind::Wrong) {
        const auto found = source.problems.find(row);
        if (found != source.problems.end()) detail.problem = found->second;
        return detail;
    }
    if (kind == CellKind::NoValue) {
        for (const std::size_t used : source.uses) {
            if (kind_of(used, row) == CellKind::Number) continue;
            detail.problem.message = name_of(used) + " has no value in this row";
            return detail;
        }
        const std::vector<double> numbers = row_of(source, row);
        detail.problem = why_no_value(source.prepared, angle_mode_, numbers[0], numbers);
        return detail;
    }
    if (kind != CellKind::Number) return detail;

    const double value = values(column)[row];
    std::vector<Formula> parts;
    std::optional<Formula> typed;
    if (calculated) {
        const ExpressionPtr with_numbers = with_cells(source.expression, row);
        const std::string& name = columns_[column].name;
        const bool only_number =
            with_numbers->kind == Kind::Number ||
            (with_numbers->kind == Kind::Negate && with_numbers->parts[0]->kind == Kind::Number);
        if (!name.empty()) parts.push_back(name_formula(name));
        if (!only_number || name.empty()) typed = formula_of(*with_numbers);
    } else {
        const ExpressionPtr written = cell_expression(column, row);
        const Expression& magnitude = written->kind == Kind::Negate ? *written->parts[0] : *written;
        if (magnitude.kind == Kind::Number) return detail;  // as it is in the cell
        typed = formula_of(*written);
    }
    if (typed) {
        if (!parts.empty()) parts.push_back(sign("="));
        parts.push_back(*typed);
    }
    ShownValue shown = shown_value(value, is_decimal(column, row), typed ? &*typed : nullptr);
    detail.copies = shown.copies;
    if (!typed || *typed != shown.formula) {
        const bool equal = shown.copies.size() > 1 || is_shown_exactly(value, shown.text);
        parts.push_back(sign(equal ? "=" : "≈"));
        parts.push_back(std::move(shown.formula));
    }
    detail.formula = sheet::row(std::move(parts));
    detail.text = text_on_one_row(*detail.formula);
    return detail;
}

std::string Table::input(std::size_t column, std::size_t row) const {
    if (row >= rows_) return "";
    switch (columns_[column].kind) {
        case ColumnKind::Typed:
        case ColumnKind::Words:
            return std::string(typed_->cell(column, row));
        case ColumnKind::Steps: {
            const double value = values(column)[row];
            if (!sources_[column].decimal) {
                if (const auto exact = find_exact(value)) return exact_input(*exact);
            }
            return std::isnan(value) ? "" : expr::format_for_display(value);
        }
        case ColumnKind::Calculated:
            break;
    }
    return "";
}

std::string Table::copied(std::size_t column, std::size_t row) const {
    const CellKind kind = kind_of(column, row);
    if (kind == CellKind::Empty || kind == CellKind::NoValue) return "";
    const bool calculated = columns_[column].kind == ColumnKind::Calculated ||
                            columns_[column].kind == ColumnKind::Steps;
    if (!calculated && !sources_[column].expressions.contains(row)) {
        const std::string_view typed = typed_->cell(column, row);
        const std::string digits = kind == CellKind::Number ? plain_digits(typed) : "";
        return digits.empty() ? std::string(typed) : digits;
    }
    return expr::format_for_display(values(column)[row]);
}

std::string Table::next_text() const {
    if (rows_ < 2 || columns_[0].kind != ColumnKind::Typed) return "";
    const std::span<const double> x = values(0);
    const double last = x[rows_ - 1];
    const double step = last - x[rows_ - 2];
    const double before = rows_ > 2 ? x[rows_ - 2] - x[rows_ - 3] : step;
    if (!(std::fabs(step) > 0) || !(std::fabs(step - before) <= 1e-9 * std::fabs(step))) return "";
    const double next = std::fabs(last + step) < 1e-9 * std::fabs(step) ? 0 : last + step;
    if (!is_decimal(0, rows_ - 1) && !is_decimal(0, rows_ - 2)) {
        if (const std::optional<ExactNumber> exact = find_exact(next)) return exact_input(*exact);
    }
    return expr::format_for_display(next);
}

std::vector<Statistic> Table::summary(std::size_t from_column, std::size_t to_column,
                                      std::size_t from_row, std::size_t to_row) const {
    ListData chosen;
    for (std::size_t c = from_column; c <= to_column; ++c) {
        const std::span<const double> numbers = values(c);
        const bool typed = columns_[c].kind == ColumnKind::Typed;
        for (std::size_t r = from_row; r <= to_row && r < rows_; ++r) {
            if (!std::isfinite(numbers[r])) continue;
            chosen.numbers.push_back(numbers[r]);
            if (std::trunc(numbers[r]) == numbers[r]) continue;  // exact
            // A number that is typed becomes the double next to it. One that is calculated, as what
            // a fit leaves over, is rounded as much as the numbers that it comes from.
            double size = std::fabs(numbers[r]);
            for (const std::size_t used : sources_[c].uses) {
                if (kind_of(used, r) != CellKind::Number) continue;
                size = std::max(size, std::fabs(values(used)[r]));
            }
            chosen.rounding += size * (typed ? 0x1p-53 : 1e-14);
        }
    }
    return summary_of(chosen);
}

// ---- Texts ----

std::string table_number(double value, int places) {
    if (value == 0) return "0";
    const double size = std::fabs(value);
    constexpr double kMostDigits = 1e10;
    const bool whole = std::trunc(value) == value;
    if (whole && size < kMostDigits) return with_real_minus(std::format("{:.0f}", value));
    // 1.234567×10⁹, and 4.54×10⁻⁵ where only 0.0000 or 0.0001 has room.
    const auto scientific = [value](int digits) {
        std::string text = expr::format_for_display(
            value, {.notation = expr::Notation::Scientific, .fix = digits - 1});
        const std::size_t e = text.find('e');
        std::size_t end = text.find_last_not_of('0', e - 1);
        if (text[end] == '.') --end;
        if (text.find('.') < e) text.erase(end + 1, e - end - 1);
        return with_power_of_ten(text);
    };
    if (size >= 1e7) return scientific(7);
    // format_for_display() rounds 1.0005 to 1.001, as people expect, but makes a power of ten of
    // the smallest numbers.
    std::string text = size < 1e-4 ? std::format("{:.{}f}", value, places)
                                   : expr::format_for_display(value, {.fix = places});
    const double rounded = std::strtod(text.c_str(), nullptr);
    if (std::fabs(value) < std::pow(10.0, 1 - places) && std::fabs(rounded - value) > 1e-9 * size) {
        return scientific(4);
    }
    if (text.find('.') != std::string::npos) {
        while (text.back() == '0') text.pop_back();
        if (text.back() == '.') text.pop_back();
    }
    return with_real_minus(text);
}

bool is_missing_mark(std::string_view cell) {
    std::string lower;
    for (const char c : cell) lower += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    constexpr std::string_view kMarks[] = {"-", "–",   "—",    "−",    "--",   "n/a",    "na",
                                           "?", "nan", "null", "none", "#n/a", "…",      "...",
                                           "/", "*",   "nil",  "無",   "无",   "missing"};
    return std::ranges::contains(kMarks, lower);
}

bool is_date_or_time(std::string_view cell) {
    // Groups of digits: 4-1-2 for 2024-1-05, with the signs between them.
    std::vector<std::size_t> digits(1, 0);
    std::string signs;
    for (const char c : cell) {
        if (is_digit(c)) {
            ++digits.back();
        } else if (c == '-' || c == '/' || c == '.' || c == ':') {
            signs += c;
            digits.push_back(0);
        } else if (c == ' ' || c == 'T') {  // 2024-01-05 12:30 is one anyway
            break;
        } else {
            return false;
        }
    }
    if (std::ranges::contains(digits, 0U)) return false;
    if (signs.find(':') != std::string::npos) return true;
    if (signs.size() != 2 || signs[0] != signs[1]) return false;
    const auto short_group = [&digits](std::size_t k) { return digits[k] <= 2; };
    const bool year_first = digits[0] == 4 && short_group(1) && short_group(2);
    const bool year_last =
        short_group(0) && short_group(1) && (digits[2] == 4 || (digits[2] == 2 && signs[0] != '-'));
    return year_first || year_last;
}

namespace {

// Whether a formula is one thing that needs no parentheses above or below a /.
bool is_one_thing(const Formula& formula, bool below) {
    if (formula.kind != FormulaKind::Row) return formula.kind != FormulaKind::Fraction;
    if (below) return false;
    return std::ranges::none_of(formula.parts, [](const Formula& part) {
        return part.kind == FormulaKind::Operator && part.text != "·" && part.text != "×";
    });
}

std::string in_parentheses(const std::string& text, bool needed) {
    return needed ? "(" + text + ")" : text;
}

}  // namespace

std::string text_on_one_row(const Formula& formula) {
    const auto part = [&formula](std::size_t k) { return text_on_one_row(formula.parts[k]); };
    const auto all_digits = [](std::string_view text) {
        return !text.empty() && text.find_first_not_of("0123456789") == std::string_view::npos;
    };
    switch (formula.kind) {
        case FormulaKind::Row: {
            std::string text;
            for (const Formula& inner : formula.parts) text += text_on_one_row(inner);
            return text;
        }
        case FormulaKind::Number:
        case FormulaKind::Name:
        case FormulaKind::Function:
        case FormulaKind::Text:
            return formula.text;
        case FormulaKind::Operator:
            return " " + formula.text + " ";
        case FormulaKind::Space:
            return " ";
        case FormulaKind::Fraction:
            return in_parentheses(part(0), !is_one_thing(formula.parts[0], false)) + "/" +
                   in_parentheses(part(1), !is_one_thing(formula.parts[1], true));
        case FormulaKind::Power: {
            const std::string exponent = part(1);
            std::string digits = exponent;
            if (digits.starts_with(kMinus)) digits = "-" + digits.substr(kMinus.size());
            if (all_digits(digits.starts_with('-') ? std::string_view(digits).substr(1)
                                                   : std::string_view(digits))) {
                return part(0) + raised(digits);
            }
            return part(0) + "^" + in_parentheses(exponent, !is_one_thing(formula.parts[1], true));
        }
        case FormulaKind::Subscript: {
            constexpr std::string_view kLowered[] = {"₀", "₁", "₂", "₃", "₄",
                                                     "₅", "₆", "₇", "₈", "₉"};
            const std::string lowered = part(1);
            if (!all_digits(lowered)) return part(0) + "_" + lowered;
            std::string text = part(0);
            for (const char digit : lowered) text += kLowered[digit - '0'];
            return text;
        }
        case FormulaKind::Root: {
            const std::string inside =
                in_parentheses(part(0), !is_one_thing(formula.parts[0], true));
            if (formula.parts.size() == 1) return "√" + inside;
            const std::string index = part(1);
            return (index == "3"        ? "∛"
                    : all_digits(index) ? raised(index) + "√"
                                        : index + "√") +
                   inside;
        }
        case FormulaKind::Choice:
            return (formula.text == "P" ? "nPr(" : "nCr(") + part(0) + ", " + part(1) + ")";
        case FormulaKind::Parentheses:
            return "(" + part(0) + ")";
        case FormulaKind::Brackets:
            return "[" + part(0) + "]";
        case FormulaKind::Absolute:
            return "|" + part(0) + "|";
        case FormulaKind::Integral:
            return "∫(" + part(2) + " d" + part(3) + ", " + part(0) + ", " + part(1) + ")";
        case FormulaKind::System:
        case FormulaKind::Lines: {
            std::string text;
            for (const Formula& row : formula.parts) {
                text += (text.empty() ? "" : ", ") + text_on_one_row(row);
            }
            return text;
        }
        case FormulaKind::Matrix: {
            const std::size_t columns = std::stoul(formula.text);
            std::string text = "[";
            for (std::size_t k = 0; k < formula.parts.size(); ++k) {
                text += (k == 0 ? "" : k % columns == 0 ? "; " : ", ") + part(k);
            }
            return text + "]";
        }
    }
    return {};  // not reached
}

}  // namespace calc::sheet

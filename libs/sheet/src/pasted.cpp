#include "calc/sheet/pasted.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <utility>

#include "calc/sheet/expression.hpp"
#include "calc/sheet/heading.hpp"
#include "calc/sheet/reader.hpp"
#include "table_maker.hpp"

namespace calc::sheet {
namespace {

using Row = std::vector<std::string>;
using Rows = std::vector<Row>;

// So many numbers below each other are a table with one column, and not lines of the sheet.
constexpr std::size_t kFewestNumbers = 3;

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool is_empty(const Row& row) {
    return std::ranges::all_of(row, [](const std::string& cell) { return cell.empty(); });
}

// ---- Rows and cells ----

// The text with \n at the end of every line, whatever program it comes from.
std::string with_plain_lines(std::string_view text) {
    if (text.starts_with("\uFEFF")) text.remove_prefix(3);  // the mark at the start of some files
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 == text.size() || text[i + 1] != '\n') result += '\n';
        } else if (text.substr(i).starts_with("\u2028")) {
            result += '\n';
            i += 2;
        } else if (text[i] != '\0') {
            result += text[i];
        }
    }
    return result;
}

// Cuts the text into cells. One that starts with a " goes to the next ", as spreadsheets write a
// cell with a separator or a new line in it.
Rows cut(std::string_view text, char separator) {
    Rows rows(1);
    std::string cell;
    const auto end_cell = [&] {
        rows.back().emplace_back(trimmed_cell(cell));
        cell.clear();
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '"' && separator != ' ' && trimmed_cell(cell).empty()) {
            const std::size_t start = i;
            std::string quoted;
            for (++i; i < text.size(); ++i) {
                if (text[i] != '"') {
                    quoted += text[i] == '\n' ? ' ' : text[i];
                } else if (i + 1 < text.size() && text[i + 1] == '"') {
                    quoted += text[i++];
                } else {
                    break;
                }
            }
            if (i < text.size()) {
                cell = quoted;
            } else {  // 5" long: it was no such cell
                i = start;
                cell += '"';
            }
        } else if (c == '\n') {
            end_cell();
            rows.emplace_back();
        } else if (c == separator) {
            if (separator != ' ' || !cell.empty()) end_cell();
        } else {
            cell += c;
        }
    }
    end_cell();
    if (separator == ' ') {
        for (Row& row : rows) std::erase(row, "");
    }
    if (separator == '|') {  // | t | v |, with a row of dashes below it
        for (Row& row : rows) {
            if (!row.empty() && row.front().empty()) row.erase(row.begin());
            if (!row.empty() && row.back().empty()) row.pop_back();
        }
        std::erase_if(rows, [](const Row& row) {
            return !is_empty(row) && std::ranges::all_of(row, [](const std::string& dashes) {
                return dashes.find_first_not_of("-: ") == std::string::npos;
            });
        });
    }
    std::erase_if(rows, is_empty);
    return rows;
}

// Whether nearly all rows have the same number of cells, and more than one.
bool is_regular(const Rows& rows) {
    std::map<std::size_t, std::size_t> counts;
    for (const Row& row : rows) ++counts[row.size()];
    const auto most =
        std::ranges::max_element(counts, {}, [](const auto& count) { return count.second; });
    return most != counts.end() && most->first >= 2 && most->second * 10 >= rows.size() * 9;
}

// The "(1" of (1, 2), (3, 4), and the "5 1" of 0,5 1,22: a comma there is no separator.
bool is_cut_through(const std::string& cell) {
    if (std::ranges::count(cell, '(') != std::ranges::count(cell, ')')) return true;
    const std::size_t space = cell.find(' ');
    return space != std::string::npos && space > 0 && space + 1 < cell.size() &&
           is_digit(cell[space - 1]) && is_digit(cell[space + 1]);
}

// 2 + 3 has spaces, but it is no row of cells.
bool has_operator_between_spaces(std::string_view text) {
    constexpr std::string_view kOperators[] = {" + ", " - ", " − ", " * ", " / ", " = ",
                                               " · ", " × ", " ^ ", " < ", " > "};
    return std::ranges::any_of(kOperators, [text](std::string_view sign) {
        return text.find(sign) != std::string_view::npos;
    });
}

bool is_column_with_commas(const Rows& lines);

Rows cells_of(std::string_view text) {
    if (text.find('\t') != std::string_view::npos) return cut(text, '\t');
    for (const char separator : {';', '|', ',', ' '}) {
        if (text.find(separator) == std::string_view::npos) continue;
        if (separator == ',' && is_column_with_commas(cut(text, '\n'))) break;
        if (separator == ' ' && has_operator_between_spaces(text)) continue;
        Rows rows = cut(text, separator);
        const bool wrong = separator == ',' && std::ranges::any_of(rows, [](const Row& row) {
                               return std::ranges::any_of(row, is_cut_through);
                           });
        if (is_regular(rows) && !wrong) return rows;
    }
    return cut(text, '\n');  // every line is one cell
}

// ---- 1,234.5 and 1,5 ----

// A cell that is only a number with commas and such in it.
struct Written {
    std::string sign{};
    std::string digits{};    // "1,234.5", without the spaces and ' of 1 234.5 and 1'234.5
    std::string exponent{};  // "e+03"
};

std::optional<Written> written_number(std::string_view cell) {
    Written written;
    if (cell.starts_with("−")) {
        written.sign = "-";
        cell.remove_prefix(std::string_view("−").size());
    } else if (cell.starts_with('-') || cell.starts_with('+')) {
        written.sign = cell.substr(0, 1);
        cell.remove_prefix(1);
    }
    constexpr std::string_view kGaps[] = {" ", "'", "’", "\u00A0", "\u202F", "\u2009"};
    std::size_t since_gap = 0;  // digits
    bool gap = false;
    while (!cell.empty()) {
        const char c = cell.front();
        if (is_digit(c) || c == ',' || c == '.') {
            const bool group = !gap || since_gap % 4 != 3;  // 1 234 567: three after each gap
            if (is_digit(c) && !group) return std::nullopt;
            if (is_digit(c)) ++since_gap;
            if (!is_digit(c) && gap && since_gap != 3) return std::nullopt;
            if (!is_digit(c)) gap = false;
            written.digits += c;
            cell.remove_prefix(1);
            continue;
        }
        if ((c == 'e' || c == 'E') && !written.digits.empty()) {
            const std::string_view rest = cell.substr(1);
            const std::size_t sign = rest.starts_with('+') || rest.starts_with('-') ? 1 : 0;
            const bool digits =
                rest.size() > sign && std::ranges::all_of(rest.substr(sign), is_digit);
            if (!digits) return std::nullopt;
            written.exponent = cell;
            break;
        }
        const auto* space = std::ranges::find_if(
            kGaps, [cell](std::string_view sign) { return cell.starts_with(sign); });
        if (space == std::end(kGaps) || since_gap == 0 || (gap && since_gap != 3) ||
            (!gap && since_gap > 3)) {
            return std::nullopt;
        }
        gap = true;
        since_gap = 0;
        cell.remove_prefix(space->size());
    }
    if (gap && since_gap != 3) return std::nullopt;
    const bool has_digit = std::ranges::any_of(written.digits, is_digit);
    return has_digit ? std::optional(written) : std::nullopt;
}

// Whether `mark` stands where it does in 1,234,567: before each three digits, and before `end`.
bool in_groups(std::string_view digits, char mark, char end) {
    digits = digits.substr(0, digits.find(end));
    std::size_t at = digits.find(mark);
    if (at == std::string_view::npos || at == 0 || at > 3 || digits[0] == '0') return false;
    while (at != std::string_view::npos) {
        digits.remove_prefix(at + 1);
        at = digits.find(mark);
        if ((at == std::string_view::npos ? digits.size() : at) != 3) return false;
    }
    return true;
}

// Whether every line is a number such as 1,250, perhaps below a name, and not two numbers with a
// comma between them. 1,250 and 2,500 could be both, but 1,000 and 2,000 are one column, as no
// table has 000 in it; and so are numbers whose thousands do not go up by equal steps.
bool is_column_with_commas(const Rows& lines) {
    std::vector<double> thousands;
    bool zero_first = false;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string& cell = lines[i].front();
        const std::optional<Written> number = written_number(cell);
        if (!number || !in_groups(number->digits, ',', '.')) {
            if (i == 0 && !number && cell.find(',') == std::string::npos) continue;
            return false;
        }
        const std::size_t comma = number->digits.find(',');
        thousands.push_back(plain_number(number->sign + number->digits.substr(0, comma)).value());
        zero_first = zero_first || number->digits[comma + 1] == '0';
    }
    if (thousands.size() < kFewestNumbers) return false;
    bool even = true;
    for (std::size_t i = 2; i < thousands.size(); ++i) {
        even = even && thousands[i] - thousands[i - 1] == thousands[1] - thousands[0];
    }
    return zero_first || !even || thousands[1] == thousands[0];
}

enum class Comma { Thousands, Decimal };

// What the commas in the numbers of a table are. 1,234 can be both, but 1,5 and 0,125 cannot.
Comma comma_in(const Rows& rows) {
    bool decimal = false;
    for (const Row& row : rows) {
        for (const std::string& cell : row) {
            if (cell.find(',') == std::string::npos) continue;
            const std::optional<Written> number = written_number(cell);
            if (!number) continue;
            const std::string& digits = number->digits;
            const std::size_t comma = digits.find(',');
            const std::size_t point = digits.find('.');
            const bool one = digits.find(',', comma + 1) == std::string::npos;
            if (point != std::string::npos && comma < point) return Comma::Thousands;
            if (!one) return Comma::Thousands;
            if (point != std::string::npos || !in_groups(digits, ',', '.')) decimal = true;
        }
    }
    return decimal ? Comma::Decimal : Comma::Thousands;
}

void write_plain_numbers(Rows& rows) {
    const Comma comma = comma_in(rows);
    for (Row& row : rows) {
        for (std::string& cell : row) {
            if (plain_number(cell)) continue;
            std::optional<Written> number = written_number(cell);
            if (!number) continue;
            std::string& digits = number->digits;
            if (comma == Comma::Thousands && in_groups(digits, ',', '.')) {
                std::erase(digits, ',');
            } else if (comma == Comma::Decimal && std::ranges::count(digits, ',') == 1) {
                if (in_groups(digits, '.', ',')) std::erase(digits, '.');
                std::ranges::replace(digits, ',', '.');
            }
            const std::string plain = number->sign + digits + number->exponent;
            if (plain_number(plain)) cell = plain;
        }
    }
}

// ---- What the cells are ----

// 2.5, 1/3 or 2pi, but not a name or a date.
bool is_number(const std::string& cell) {
    if (cell.empty()) return false;
    if (plain_number(cell)) return true;
    if (is_date_or_time(cell)) return false;
    const Tokens read = tokenize(cell);
    if (read.problem) return false;
    const auto expression = read_expression(read.tokens, {}, "");
    if (!expression) return false;
    const Uses uses = uses_of(**expression);
    return uses.variables.empty() && uses.functions.empty() && !uses.ans;
}

// Something that cannot be a value: "t (s)", but not "2.5" or "n/a".
bool is_label(const std::string& cell) {
    return !cell.empty() && !is_number(cell) && !is_missing_mark(cell);
}

Rows turned(const Rows& rows) {
    Rows result(rows.front().size(), Row(rows.size()));
    for (std::size_t r = 0; r < rows.size(); ++r) {
        for (std::size_t c = 0; c < rows[r].size(); ++c) result[c][r] = rows[r][c];
    }
    return result;
}

bool is_year(const std::string& cell) {
    return cell.size() == 4 && std::ranges::all_of(cell, is_digit) &&
           (cell[0] == '1' || cell[0] == '2');
}

// Whether the first row says what is below it: words, or a word above numbers, or years.
bool has_headings(const Rows& rows) {
    const Row& row = rows[0];
    if (std::ranges::none_of(row, is_label)) return false;
    if (std::ranges::none_of(row, is_number)) return true;
    for (std::size_t c = 0; c < row.size(); ++c) {
        if (is_label(row[c]) && is_number(rows[1][c])) return true;
    }
    return std::ranges::all_of(
        row, [](const std::string& cell) { return !is_number(cell) || is_year(cell); });
}

// Whether the names are in the first column: t 0 1 2 3 above v 0.3 1.2 2.3 3.1. The names of eight
// planets above each other are a column of their own.
bool is_sideways(const Rows& rows) {
    const std::size_t width = rows.front().size();
    const bool names =
        std::ranges::all_of(rows, [](const Row& row) { return is_label(row.front()); });
    if (names) {
        const bool values = std::ranges::all_of(rows, [](const Row& row) {
            return std::ranges::none_of(row.begin() + 1, row.end(), is_label);
        });
        return values && rows.size() < width;
    }
    return rows.size() * 2 <= width && std::ranges::none_of(rows, [](const Row& row) {
               return std::ranges::any_of(row, is_label);
           });
}

// Takes the headings away from the top of the rows, with a row of units below them: s, m/s. They
// are empty if there are none.
Row take_headings(Rows& rows) {
    Row headings(rows.front().size());
    if (!has_headings(rows)) return headings;
    headings = rows.front();
    rows.erase(rows.begin());
    const auto is_unit_cell = [](const std::string& cell) { return cell.empty() || is_unit(cell); };
    if (rows.size() > 1 && std::ranges::all_of(rows.front(), is_unit_cell) &&
        std::ranges::none_of(rows.front(), is_number)) {
        for (std::size_t c = 0; c < headings.size(); ++c) {
            const std::string& unit = rows.front()[c];
            if (unit.empty()) continue;
            headings[c] +=
                unit.starts_with('(') || unit.starts_with('[') ? " " + unit : " (" + unit + ")";
        }
        rows.erase(rows.begin());
    }
    return headings;
}

// Only one column is a table if it is nothing but numbers, perhaps below a name: 2 + 3 and 4 + 5
// below each other are two lines of the sheet, and so are y = 2x and 3.
bool is_column_of_numbers(const std::string& heading, const Rows& rows) {
    std::size_t numbers = 0;
    for (const Row& row : rows) {
        if (plain_number(row.front())) {
            ++numbers;
        } else if (!is_missing_mark(row.front())) {
            return false;
        }
    }
    const Heading read = read_heading(heading, true, {}, {});
    return numbers >= kFewestNumbers && read.formula.empty() &&
           heading.find('=') == std::string::npos;
}

}  // namespace

std::vector<std::vector<std::string>> read_pasted_cells(std::string_view text) {
    Rows rows = cells_of(with_plain_lines(text));
    if (rows.empty()) rows.emplace_back(1);
    std::size_t width = 1;
    for (const Row& row : rows) width = std::max(width, row.size());
    for (Row& row : rows) row.resize(width);
    write_plain_numbers(rows);
    return rows;
}

std::optional<PastedTable> read_pasted_table(std::string_view text) {
    Rows rows = read_pasted_cells(text);
    // A title above it, which is alone in its row
    const auto only_one = [](const Row& row) {
        return !row.front().empty() && std::ranges::count(row, "") + 1 == std::ssize(row);
    };
    while (rows.size() > 2 && rows.front().size() > 1 && only_one(rows[0]) &&
           is_label(rows[0][0]) && std::ranges::any_of(rows[1], is_label) && !only_one(rows[1])) {
        rows.erase(rows.begin());
    }
    if (rows.size() < 2) return std::nullopt;
    for (std::size_t c = rows.front().size(); c-- > 0 && rows.front().size() > 1;) {
        const bool empty =
            std::ranges::all_of(rows, [c](const Row& row) { return row[c].empty(); });
        if (!empty) continue;
        for (Row& row : rows) row.erase(row.begin() + static_cast<std::ptrdiff_t>(c));
    }
    const bool one_column = rows.front().size() == 1;
    if (!one_column && !has_headings(rows) && is_sideways(rows)) rows = turned(rows);
    const Row headings = take_headings(rows);
    if (one_column && !is_column_of_numbers(headings.front(), rows)) return std::nullopt;

    std::size_t numbers = 0;
    std::size_t filled = 0;
    for (const Row& row : rows) {
        for (const std::string& cell : row) {
            if (is_number(cell)) ++numbers;
            if (!cell.empty() && !is_missing_mark(cell)) ++filled;
        }
    }
    if (numbers < 2 || numbers * 2 < filled) return std::nullopt;

    PastedTable table;
    table.rows_left_out = rows.size() > kMaxTableRows ? rows.size() - kMaxTableRows : 0;
    rows.resize(std::min(rows.size(), kMaxTableRows));
    for (std::size_t c = 0; c < headings.size() && table.columns.size() < kMaxTableColumns; ++c) {
        TypedColumn column{.heading = headings[c]};
        for (const Row& row : rows) column.cells.push_back(row[c]);
        table.columns.push_back(std::move(column));
    }
    return table;
}

}  // namespace calc::sheet

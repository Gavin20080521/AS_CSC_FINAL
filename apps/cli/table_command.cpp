#include "table_command.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <format>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include "calc/expr/display.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/evaluator.hpp"
#include "calc/expr/functions.hpp"
#include "calc/expr/lexer.hpp"
#include "calc/expr/parentheses.hpp"
#include "calc/graph/table.hpp"
#include "calc/graph/x_values.hpp"
#include "repl.hpp"

namespace calc::cli {
namespace {

constexpr std::string_view kName = ":table";
constexpr std::string_view kSpaces = " \t";
constexpr std::string_view kBetweenNames = " \t,";
constexpr std::string_view kNoValue = "ERROR";  // as in the cells of a TI-84
constexpr std::size_t kMaxWidth = 80;           // of a table: a terminal window when it opens

// ---- Reading the command ----

// A piece of the command, and where it starts in it.
struct Part {
    std::size_t begin = 0;
    std::string_view text;

    expr::Span span() const { return {begin, begin + text.size()}; }
};

// The words that start the numbers of the range (T1).
enum Keyword : std::size_t { kFrom, kTo, kStep };
constexpr std::array<std::string_view, 3> kKeywords = {"from", "to", "step"};

// What the command asks for: ":table Y1 from -2 step 0.5" has the name "Y1", and the expressions
// "-2" for from, none for to, and "0.5" for step.
struct Request {
    std::vector<Part> names;
    std::array<std::optional<Part>, kKeywords.size()> numbers{};
    Part range;  // from the first keyword to the end of the line
};

// The piece between `begin` and `end`, without the spaces around it.
Part piece(std::string_view command, std::size_t begin, std::size_t end) {
    while (begin < end && kSpaces.contains(command[begin])) ++begin;
    while (begin < end && kSpaces.contains(command[end - 1])) --end;
    return {begin, command.substr(begin, end - begin)};
}

// One of the keywords in the command, from `begin` to `end`.
struct KeywordPlace {
    Keyword keyword;
    std::size_t begin;
    std::size_t end;
};

// The keywords of the command, in order. A keyword is a whole word, unlike the "to" of "total",
// but a number can follow it at once, as in "from-2".
std::vector<KeywordPlace> find_keywords(std::string_view command) {
    const auto is_letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    std::vector<KeywordPlace> places;
    for (std::size_t begin = kName.size(); begin < command.size(); ++begin) {
        if (!kBetweenNames.contains(command[begin - 1])) continue;
        for (const Keyword keyword : {kFrom, kTo, kStep}) {
            const std::size_t end = begin + kKeywords[keyword].size();
            if (command.substr(begin).starts_with(kKeywords[keyword]) &&
                (end == command.size() || !is_letter(command[end]))) {
                places.push_back({keyword, begin, end});
            }
        }
    }
    return places;
}

// The names between ":table" and the range, with spaces or commas between them.
expr::Result<std::vector<Part>> read_names(std::string_view command, std::size_t end) {
    std::vector<Part> names;
    for (std::size_t pos = kName.size(); pos < end;) {
        const std::size_t begin = std::min(command.find_first_not_of(kBetweenNames, pos), end);
        if (begin == end) break;
        pos = std::min(command.find_first_of(kBetweenNames, begin), end);
        const Part name{begin, command.substr(begin, pos - begin)};
        // Such as "Y12", which the lexer explains
        if (const auto tokens = expr::tokenize(name.text); !tokens) {
            const expr::Span span = tokens.error().span;
            return expr::fail(tokens.error().kind, tokens.error().message,
                              {begin + span.begin, begin + span.end});
        }
        if (name.text.size() != 2 || !expr::starts_with_function_name(name.text)) {
            return expr::fail(expr::ErrorKind::Syntax,
                              std::format("Unexpected '{}' (write it as in :table Y1 Y2 from -2 to "
                                          "2 step 0.5)",
                                          name.text),
                              name.span());
        }
        names.push_back(name);
    }
    return names;
}

expr::Result<Request> read_command(std::string_view command) {
    const std::vector<KeywordPlace> keywords = find_keywords(command);
    const std::size_t range_begin = keywords.empty() ? command.size() : keywords.front().begin;
    expr::Result<std::vector<Part>> names = read_names(command, range_begin);
    if (!names) return std::unexpected(names.error());

    Request request{std::move(*names), {}, piece(command, range_begin, command.size())};
    for (std::size_t i = 0; i < keywords.size(); ++i) {
        const auto& [keyword, begin, end] = keywords[i];
        const std::size_t next = i + 1 < keywords.size() ? keywords[i + 1].begin : command.size();
        const Part number = piece(command, end, next);
        if (request.numbers[keyword]) {
            return expr::fail(expr::ErrorKind::Syntax,
                              std::format("'{}' is given twice", kKeywords[keyword]), {begin, end});
        }
        if (number.text.empty()) {
            return expr::fail(
                expr::ErrorKind::Syntax,
                std::format("Missing a number after '{}', as in from -2 to 2 step 0.5",
                            kKeywords[keyword]),
                {end, end});
        }
        request.numbers[keyword] = number;
    }
    return request;
}

// The value of an expression in the range, such as 2pi: calculated like a line of its own, also
// with the ')' that are missing at its end (S4).
expr::Result<double> value_of(const Part& number, const expr::Context& context) {
    const expr::Result<expr::LineValue> line =
        expr::evaluate_line(expr::close_parentheses(number.text), context);
    if (!line) {
        expr::Error error = line.error();
        if (!error.in_function) {                        // then the place is in the command
            const std::size_t end = number.text.size();  // without the ')' added
            error.span = {number.begin + std::min(error.span.begin, end),
                          number.begin + std::min(error.span.end, end)};
        }
        return std::unexpected(error);
    }
    if (line->store_into || line->as_fraction) {
        return expr::fail(expr::ErrorKind::Syntax,
                          "A number of the range cannot be stored or shown as a fraction",
                          number.span());
    }
    return line->value;
}

// The x values that the command asks for.
expr::Result<std::vector<double>> read_x_values(const Request& request,
                                                const expr::Context& context) {
    graph::Range range;
    for (const Keyword keyword : {kFrom, kTo, kStep}) {
        if (!request.numbers[keyword]) continue;
        const expr::Result<double> value = value_of(*request.numbers[keyword], context);
        if (!value) return std::unexpected(value.error());
        if (keyword == kFrom) range.from = *value;
        if (keyword == kTo) range.to = *value;
        if (keyword == kStep) range.step = *value;
    }
    std::expected<std::vector<double>, std::string> x = graph::x_values(range);
    if (!x) return expr::fail(expr::ErrorKind::Argument, x.error(), request.range.span());
    return std::move(*x);
}

// The digits of the functions that the command names, each one once, or else of all functions.
expr::Result<std::string> read_digits(const Request& request, const expr::Functions& functions) {
    std::string digits;
    for (const Part& name : request.names) {
        const char digit = name.text[1];
        if (!functions.contains(digit)) {
            return expr::fail(expr::ErrorKind::Syntax, expr::undefined_function_message(digit),
                              name.span());
        }
        if (!digits.contains(digit)) digits += digit;
    }
    if (request.names.empty()) {
        for (const auto& [digit, function] : functions) digits += digit;
    }
    return digits;
}

// ---- Printing the table ----

// Puts spaces before the numbers, so that their points are under each other, or the places
// where a point would be: after the 2 of "-2", and before the e of "1e-5".
void line_up_points(std::vector<std::string>& cells) {
    const auto digits_before_point = [](const std::string& number) {
        return std::min(number.find_first_of(".e"), number.size());
    };
    std::size_t most = 0;
    for (const std::string& cell : cells) {
        if (cell != kNoValue) most = std::max(most, digits_before_point(cell));
    }
    for (std::string& cell : cells) {
        if (cell != kNoValue) cell.insert(0, most - digits_before_point(cell), ' ');
    }
}

// A column as text, and the width of its longest line.
struct TextColumn {
    TextColumn(std::string name, std::vector<std::string> numbers)
        : header(std::move(name)), cells(std::move(numbers)), width(header.size()) {
        line_up_points(cells);
        for (const std::string& cell : cells) width = std::max(width, cell.size());
    }

    std::string header;
    std::vector<std::string> cells;
    std::size_t width;
};

TextColumn x_column(const std::vector<double>& x, const session::Session& session) {
    std::vector<std::string> cells;
    for (const double value : x) cells.push_back(x_text(value, session));
    return {"x", std::move(cells)};
}

TextColumn function_column(const graph::Column& column, const session::Session& session) {
    std::vector<std::string> cells;
    for (const expr::Result<double>& value : column.cells) {
        cells.push_back(value ? expr::format_for_display(*value, session.display_mode())
                              : std::string(kNoValue));
    }
    return {expr::function_name(column.digit), std::move(cells)};
}

// Prints `x` and the columns from `first` to `last - 1` next to each other.
void print_columns(std::ostream& out, const TextColumn& x, const std::vector<TextColumn>& columns,
                   std::size_t first, std::size_t last) {
    const auto print_line = [&](const auto& text_of) {
        std::string line = std::format("  {:<{}}", text_of(x), x.width);
        for (std::size_t i = first; i < last; ++i) {
            line += std::format("  {:<{}}", text_of(columns[i]), columns[i].width);
        }
        line.resize(line.find_last_not_of(' ') + 1);
        out << line << '\n';
    };
    print_line([](const TextColumn& column) { return column.header; });
    for (std::size_t row = 0; row < x.cells.size(); ++row) {
        print_line([row](const TextColumn& column) { return column.cells[row]; });
    }
}

// Prints the table. If it is wider than kMaxWidth, the columns that do not fit come in another
// table below, which has the x values again.
void print_table(std::ostream& out, const TextColumn& x, const std::vector<TextColumn>& columns) {
    for (std::size_t first = 0; first < columns.size();) {
        std::size_t width = 2 + x.width;
        std::size_t last = first;
        while (last < columns.size() &&
               (last == first || width + 2 + columns[last].width <= kMaxWidth)) {
            width += 2 + columns[last].width;
            ++last;
        }
        if (first > 0) out << '\n';
        print_columns(out, x, columns, first, last);
        first = last;
    }
}

// Why cells of a function have no value, one line for each reason: "Y2, x = 0: Division by zero",
// or "Y3, x = -0.3 and 2 more: ..." if the reason is the same for three x.
void print_reasons(std::ostream& out, const graph::Column& column, const std::vector<double>& x,
                   const session::Session& session) {
    struct Reason {
        std::string message;
        double first_x = 0;
        std::size_t count = 0;
    };
    std::vector<Reason> reasons;
    for (std::size_t row = 0; row < column.cells.size(); ++row) {
        if (column.cells[row]) continue;
        const std::string& message = column.cells[row].error().message;
        const auto same = std::ranges::find(reasons, message, &Reason::message);
        if (same == reasons.end()) {
            reasons.push_back({message, x[row], 1});
        } else {
            ++same->count;
        }
    }
    for (const Reason& reason : reasons) {
        const std::string more =
            reason.count > 1 ? std::format(" and {} more", reason.count - 1) : "";
        out << std::format("{}, x = {}{}: {}\n", expr::function_name(column.digit),
                           x_text(reason.first_x, session), more, reason.message);
    }
}

}  // namespace

void table_command(std::ostream& out, const session::Session& session, std::string_view command) {
    const expr::Context context = session.context();
    const expr::Result<Request> request = read_command(command);
    if (!request) return print_error(out, command, request.error(), session);
    if (request->names.empty() && context.functions.empty()) {
        out << kNoFunctions;
        return;
    }
    const expr::Result<std::string> digits = read_digits(*request, context.functions);
    if (!digits) return print_error(out, command, digits.error(), session);
    expr::Result<std::vector<double>> x = read_x_values(*request, context);
    if (!x) return print_error(out, command, x.error(), session);

    const expr::Result<graph::Table> table = graph::make_table(std::move(*x), *digits, context);
    if (!table) {
        out << "Error: " << table.error().message << '\n';
        return;
    }
    std::vector<TextColumn> columns;
    for (const graph::Column& column : table->columns) {
        if (!column.error) columns.push_back(function_column(column, session));
    }
    print_table(out, x_column(table->x, session), columns);
    for (const graph::Column& column : table->columns) {
        print_reasons(out, column, table->x, session);
    }
    // A function with a mistake in it has no column. The others do not have to wait for it.
    for (const graph::Column& column : table->columns) {
        if (!column.error) continue;
        if (column.error->in_function) {
            print_error(out, command, *column.error, session);
        } else {  // too much to calculate
            out << std::format("Error: {}, in {}\n", column.error->message,
                               expr::function_name(column.digit));
        }
    }
}

}  // namespace calc::cli

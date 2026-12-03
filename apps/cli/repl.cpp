#include "repl.hpp"

#include <algorithm>
#include <format>
#include <istream>
#include <ostream>

#include "calc/expr/evaluator.hpp"
#include "calc/expr/limits.hpp"
#include "calc/expr/number.hpp"

namespace calc::cli {
namespace {

constexpr std::string_view kBanner =
    "Calculator (first runnable loop). Type an expression such as (1+2)*3, or :help.\n";

constexpr std::string_view kHelp =
    "Type an arithmetic expression and press Enter, for example (1+2)*3.\n"
    "  Numbers:    12  1.5  .5  2.5e-3   (an e right after a number always starts an "
    "exponent)\n"
    "  Operators:  + - * / and parentheses; * and / are done before + and -\n"
    "  Write every multiplication with *, for example 2*(3+4).\n"
    "Commands:\n"
    "  :help   show this help\n"
    "  :quit   exit (:q and the end of the input, Ctrl-D, also exit)\n";

std::string_view trim(std::string_view text) {
    const auto is_space = [](char c) { return c == ' ' || c == '\t'; };
    while (!text.empty() && is_space(text.front())) text.remove_prefix(1);
    while (!text.empty() && is_space(text.back())) text.remove_suffix(1);
    return text;
}

void print_error(std::ostream& out, std::string_view input, const expr::Error& error) {
    out << "Error: " << error.message << '\n' << error_marker(input, error.span);
}

// Returns false when the loop should stop.
bool run_command(std::ostream& out, std::string_view command) {
    if (command == ":quit" || command == ":q") return false;
    if (command == ":help") {
        out << kHelp;
    } else {
        out << std::format("Error: Unknown command '{}'. Type :help to see the commands.\n",
                           command);
    }
    return true;
}

}  // namespace

std::optional<InputLine> read_line(std::istream& in, std::size_t limit) {
    InputLine line;
    bool read_anything = false;
    char last = '\0';
    char c = '\0';
    while (in.get(c)) {
        read_anything = true;
        if (c == '\n') break;
        if (line.text.size() < limit) line.text.push_back(c);
        ++line.length;
        last = c;
    }
    if (!read_anything) return std::nullopt;  // end of the input
    if (last == '\r') {
        --line.length;
        if (line.text.size() > line.length) line.text.pop_back();
    }
    return line;
}

std::string error_marker(std::string_view input, expr::Span span) {
    const std::size_t begin = std::min(span.begin, input.size());
    const std::size_t end = std::clamp(span.end, begin, input.size());
    std::string marks = "  ";
    for (std::size_t i = 0; i < begin; ++i) marks += input[i] == '\t' ? '\t' : ' ';
    // One mark per character: UTF-8 continuation bytes (binary 10xxxxxx) are not counted.
    std::size_t width = 0;
    for (std::size_t i = begin; i < end; ++i) {
        if ((static_cast<unsigned char>(input[i]) & 0xC0) != 0x80) ++width;
    }
    marks.append(std::max<std::size_t>(width, 1), '^');
    return std::format("  {}\n{}\n", input, marks);
}

int run_repl(std::istream& in, std::ostream& out, const Options& options) {
    out << kBanner;
    bool at_end_of_input = false;
    while (true) {
        if (options.show_prompt) out << "> " << std::flush;
        const std::optional<InputLine> line = read_line(in, expr::kMaxInputLength);
        if (!line) {
            at_end_of_input = true;
            break;
        }
        // Check the length first: a line over the limit was not stored completely.
        if (line->length > expr::kMaxInputLength) {
            out << std::format("Error: Input is too long: {} characters (the limit is {})\n",
                               line->length, expr::kMaxInputLength);
            continue;
        }
        const std::string_view text = trim(line->text);
        if (text.empty()) continue;
        if (text.front() == ':') {
            if (!run_command(out, text)) break;
            continue;
        }
        const expr::Result<double> value = expr::evaluate_text(text);
        if (value) {
            out << "= " << expr::format_for_display(*value) << '\n';
        } else {
            print_error(out, text, value.error());  // then keep reading: the loop goes on
        }
    }
    // After Ctrl-D in a terminal, end the prompt line so the shell starts on a new line.
    if (at_end_of_input && options.show_prompt) out << '\n';
    return 0;
}

}  // namespace calc::cli

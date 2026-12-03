#include "calc/expr/number.hpp"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <format>
#include <system_error>

#include "decimal.hpp"

namespace calc::expr {

std::string format_for_display(double value) {
    if (value == 0) return "0";  // also turns -0 into 0 (N6)
    // "g" with precision 10: at most 10 significant digits, and scientific notation when
    // the exponent is below -4 or at least 10, the same rule as printf's %.10g.
    const std::string text = std::format("{:.10g}", value);
    const std::size_t e = text.find('e');
    if (e == std::string::npos) return text;

    // Tidy the exponent: "1.5e+20" -> "1.5e20" and "1e-05" -> "1e-5".
    std::string tidy = text.substr(0, e + 1);
    std::size_t pos = e + 1;
    if (text[pos] == '-') tidy += '-';
    if (text[pos] == '+' || text[pos] == '-') ++pos;
    while (pos + 1 < text.size() && text[pos] == '0') ++pos;  // keep at least one digit
    tidy += text.substr(pos);
    return tidy;
}

std::string format_exact(double value) {
    if (value == 0) return "0";
    // Without a format argument, to_chars writes the shortest text that reads back as
    // exactly the same double. 32 characters are more than enough (the longest is 24).
    char buffer[32];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof buffer, value);
    if (result.ec != std::errc{}) return "0";  // not reached for a 32-byte buffer
    return std::string(buffer, result.ptr);
}

std::optional<double> parse_exact(std::string_view text) {
    std::size_t pos = 0;
    std::size_t digits = 0;
    auto skip_digits = [&] {
        while (pos < text.size() && detail::is_digit(text[pos])) {
            ++pos;
            ++digits;
        }
    };

    if (pos < text.size() && text[pos] == '-') ++pos;
    skip_digits();
    if (pos < text.size() && text[pos] == '.') {
        ++pos;
        skip_digits();
    }
    if (digits == 0) return std::nullopt;
    if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E')) {
        ++pos;
        if (pos < text.size() && (text[pos] == '+' || text[pos] == '-')) ++pos;
        digits = 0;
        skip_digits();
        if (digits == 0) return std::nullopt;
    }
    if (pos != text.size()) return std::nullopt;

    const double value = detail::decimal_to_double(text);
    if (!std::isfinite(value)) return std::nullopt;
    return value == 0 ? 0.0 : value;
}

}  // namespace calc::expr

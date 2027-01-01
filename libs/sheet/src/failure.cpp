#include "failure.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <span>
#include <utility>

#include "calc/sheet/derivative.hpp"
#include "calc/sheet/exact.hpp"
#include "names.hpp"

namespace calc::sheet {
namespace {

using expr::Builtin;
using expr::ErrorKind;

// What input_text() gives, with the signs that the line shows: "2π r − 3" for "2pi r - 3". Its
// spaces do not break, so that it stays on one row.
std::string with_real_signs(std::string_view text) {
    const auto is_in_word = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    std::string result;
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t start = i;
        while (i < text.size() && is_in_word(text[i])) ++i;
        if (i > start) {
            const std::string_view word = text.substr(start, i - start);
            result += word == "pi" ? "π" : shown_name(word);
            continue;
        }
        const char c = text[i++];
        if (c == '-') {
            result += "−";
        } else if (c == '*') {
            result += "·";
        } else if (c == ' ') {
            result += "\u00A0";
        } else {
            result += c;
        }
    }
    return result;
}

// ", but 2 − 5 is −3", or "" if there is no text for the part.
std::string part_is(std::string_view before, const Expression& part, double value) {
    const std::string text = text_of_part(part);
    return text.empty() ? "" : std::format("{}{} is {}", before, text, shown_number(value));
}

Reason reason_of_special(const Expression& e, std::span<const double> operands) {
    if (!has_special_value(e)) return {"This cannot be calculated yet", &e};
    const SpecialReason reason = why_no_special_value(e, operands.first(e.parts.size()));
    if (reason.part >= e.parts.size()) return {reason.message, &e};
    const Expression& part = *e.parts[reason.part];
    const std::string_view before = e.special->id == SpecialId::Angle ? ", and " : ", but ";
    std::string message = reason.message + part_is(before, part, operands[reason.part]);
    // The numbers of a distribution are in the line of its X.
    if (reason.part >= own_parts(e)) return {shown_name(e.name) + ": " + message, &e};
    return {std::move(message), &part};
}

}  // namespace

std::string text_of_part(const Expression& part) {
    constexpr std::size_t kLongest = 30;
    const Expression& number = part.kind == Kind::Negate ? *part.parts[0] : part;
    if (number.kind == Kind::Number || number.kind == Kind::Constant) return "";
    const auto is_calculated = [](const auto& self, const Expression& e) -> bool {
        if (e.kind == Kind::Number && e.name.empty()) return true;
        return std::ranges::any_of(
            e.parts, [&self](const ExpressionPtr& inner) { return self(self, *inner); });
    };
    if (is_calculated(is_calculated, part)) return "";
    const std::string text = input_text(part);
    return text.size() > kLongest ? "" : with_real_signs(text);
}

Reason reason_of(const Failure& failure, ErrorKind kind, expr::AngleMode angle_mode) {
    if (failure.not_real != nullptr) {
        const std::string value = shown_number(failure.value);
        const std::string text = text_of_part(*failure.not_real);
        return {std::format("This has to be a real number, but {} is {}",
                            text.empty() || text == value ? "it" : text, value),
                failure.not_real};
    }
    const Expression& e = *failure.operation;
    if (e.kind == Kind::Special) return reason_of_special(e, failure.operands);
    const double left = failure.operands[0];
    const double right = failure.operands[1];
    if (kind == ErrorKind::Overflow) {
        return {"This is too large. Numbers go up to about 1.8·10^308", &e};
    }
    const Expression& first = *e.parts[0];
    if (e.kind == Kind::Divide) {
        const Expression& divisor = *e.parts[1];
        return {"Division by zero" + part_is(", because ", divisor, right), &divisor};
    }
    if (e.kind == Kind::Power && left == 0) {
        return {(failure.complex ? "0 to this power has no value"
                                 : "0 to a negative power is a division by zero") +
                    part_is(", and ", first, left),
                &e};
    }
    if (e.kind == Kind::Power) {
        const bool root = std::trunc(right) == right;
        return {(root ? "An even root of a negative number is not a real number"
                      : "A negative number to this power is not a real number") +
                    part_is(", and ", first, left),
                &e};
    }
    const std::string_view name = e.builtin->name;
    switch (e.builtin->id) {
        case Builtin::Sqrt:
            return {"A negative number has no real square root" + part_is(", and ", first, left),
                    &first};
        case Builtin::Root:
            if (kind == ErrorKind::Argument) {
                return {
                    "The second value of root has to be a whole number from 1, as in root(8, 3)" +
                        part_is(", but ", *e.parts[1], right),
                    e.parts[1].get()};
            }
            return {"An even root of a negative number is not a real number" +
                        part_is(", and ", first, left),
                    &first};
        case Builtin::Tan: {
            const Expression& angle = first.kind == Kind::Negate ? *first.parts[0] : first;
            const bool degrees =
                angle_mode == expr::AngleMode::Degrees || degrees_of(angle) != nullptr;
            return {"tan has no value at " + shown_number(left) + (degrees ? "°" : ""), &first};
        }
        case Builtin::Asin:
        case Builtin::Acos:
            return {std::format("{} needs a number from −1 to 1{}", name,
                                part_is(", but ", first, left)),
                    &first};
        case Builtin::Atan:
            return {"atan has no value at i and −i", &first};
        default:  // ln and log
            return {std::format("{} needs a number greater than 0{}", name,
                                part_is(", but ", first, left)),
                    &first};
    }
}

}  // namespace calc::sheet

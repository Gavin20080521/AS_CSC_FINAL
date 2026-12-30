#include "names.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace calc::sheet {
namespace {

// Greek letters that are typed as words.
constexpr std::pair<std::string_view, std::string_view> kGreek[] = {
    {"alpha", "α"}, {"beta", "β"},   {"gamma", "γ"}, {"delta", "δ"}, {"epsilon", "ε"},
    {"theta", "θ"}, {"lambda", "λ"}, {"mu", "μ"},    {"rho", "ρ"},   {"sigma", "σ"},
    {"tau", "τ"},   {"phi", "φ"},    {"chi", "χ"},   {"omega", "ω"}, {"Delta", "Δ"},
    {"Sigma", "Σ"}, {"Omega", "Ω"},
};

}  // namespace

NameParts parts_of_name(std::string_view name) {
    NameParts parts{.main = name};
    // What comes after _, or else the digits at the end, is lowered.
    const std::size_t line = name.find('_');
    if (line != std::string_view::npos && line > 0) {
        parts.main = name.substr(0, line);
        parts.lowered = name.substr(line + 1);
    } else if (line == std::string_view::npos) {
        const std::size_t letters = name.find_last_not_of("0123456789") + 1;
        if (letters > 0) {
            parts.main = name.substr(0, letters);
            parts.lowered = name.substr(letters);
        }
    }
    const auto* greek = std::ranges::find(kGreek, parts.main,
                                          &std::pair<std::string_view, std::string_view>::first);
    if (greek != std::end(kGreek)) parts.greek = greek->second;
    return parts;
}

std::string_view greek_word(std::string_view letter) {
    const auto* greek =
        std::ranges::find(kGreek, letter, &std::pair<std::string_view, std::string_view>::second);
    return greek == std::end(kGreek) ? std::string_view() : greek->first;
}

bool is_same_in_any_case(std::string_view one, std::string_view other) {
    const auto lower = [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    };
    return std::ranges::equal(one, other, {}, lower, lower);
}

std::string shown_name(std::string_view name) {
    const NameParts parts = parts_of_name(name);
    if (parts.greek.empty()) return std::string(name);
    return std::string(parts.greek) + std::string(name.substr(parts.main.size()));
}

std::string curve_of_y(std::size_t line) { return std::string(kCurveOfY) + std::to_string(line); }

bool is_curve_of_y(std::string_view name) { return name.starts_with(kCurveOfY); }

std::string nameless_column(std::size_t column) { return "@" + std::to_string(column); }

bool is_nameless_column(std::string_view name) { return name.starts_with('@'); }

std::string shown_function(std::string_view name) {
    if (!is_curve_of_y(name)) return shown_name(name);
    const std::size_t primes = std::min(name.find('\''), name.size());
    return "y" + std::string(name.substr(primes));
}

std::string listed(const std::vector<std::string>& texts, std::string_view last) {
    std::string text;
    for (std::size_t i = 0; i < texts.size(); ++i) {
        if (i > 0) text += i + 1 == texts.size() ? " " + std::string(last) + " " : ", ";
        text += texts[i];
    }
    return text;
}

}  // namespace calc::sheet

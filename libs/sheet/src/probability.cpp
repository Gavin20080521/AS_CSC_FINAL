#include "probability.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace calc::sheet {
namespace {

bool is_capital(char c) { return c >= 'A' && c <= 'Z'; }

bool is_sign(TokenKind kind) { return is_comparison(kind) || kind == TokenKind::Equals; }

bool is_defined(std::string_view name, const Names& names) {
    return names.variables.contains(name) || names.functions.contains(name);
}

// How long the P or Pr at the end of a word is, or 0.
std::size_t letters_of_p(std::string_view word) {
    if (word.ends_with("Pr")) return 2;
    return word.ends_with('P') || word == "p" ? 1 : 0;
}

// The capital letter for a small one: X for x, and X1 for x1.
std::string with_capital(std::string_view name) {
    std::string result(name);
    if (!result.empty() && result[0] >= 'a' && result[0] <= 'z') {
        result[0] = static_cast<char>(result[0] - 'a' + 'A');
    }
    return result;
}

bool is_one_letter(std::string_view name) {
    return !name.empty() &&
           name.substr(1).find_first_not_of("0123456789") == std::string_view::npos;
}

constexpr std::pair<std::string_view, SpecialId> kMoments[] = {
    {"E", SpecialId::Mean},           {"mean", SpecialId::Mean},
    {"Var", SpecialId::Variance},     {"var", SpecialId::Variance},
    {"stdev", SpecialId::Deviation},  {"StDev", SpecialId::Deviation},
    {"stddev", SpecialId::Deviation}, {"SD", SpecialId::Deviation},
    {"sd", SpecialId::Deviation},
};

}  // namespace

std::optional<ProbabilityPlace> probability_at(std::span<const Token> tokens, std::size_t word) {
    if (tokens[word].kind != TokenKind::Word || tokens[word + 1].kind != TokenKind::Open) {
        return std::nullopt;
    }
    const std::size_t letters = letters_of_p(tokens[word].text);
    if (letters == 0) return std::nullopt;
    ProbabilityPlace place{.letters = letters, .open = word + 1};
    int depth = 0;
    int signs = 0;  // right inside it
    int bars = 0;
    std::size_t second_equals = 0;  // the = after another sign, which closes a P( without a )
    std::size_t k = place.open;
    for (; tokens[k].kind != TokenKind::End; ++k) {
        const TokenKind kind = tokens[k].kind;
        if (opens(kind)) ++depth;
        if (closes(kind) && --depth == 0) break;
        if (depth == 1 && kind == TokenKind::Bar) ++bars;
        if (depth != 1 || !is_sign(kind)) continue;
        if (signs > 0 && kind == TokenKind::Equals && second_equals == 0) second_equals = k;
        ++signs;
    }
    if (signs == 0 && bars != 1) return std::nullopt;  // P(A | B) has one
    const bool closed = tokens[k].kind == TokenKind::Close;
    place.close = !closed && second_equals > 0 ? second_equals : k;
    return place;
}

std::size_t bars_around(std::span<const Token> tokens, std::size_t name) {
    if (name < 1 || name + 1 >= tokens.size()) return 0;
    const TokenKind before = tokens[name - 1].kind;
    const TokenKind behind = tokens[name + 1].kind;
    if (before == TokenKind::Bar && behind == TokenKind::Bar) return 1;
    const bool abs = name > 1 && before == TokenKind::Open && behind == TokenKind::Close &&
                     tokens[name - 2].kind == TokenKind::Word && tokens[name - 2].text == "abs";
    return abs ? 2 : 0;
}

std::optional<RandomPlace> random_in(std::span<const Token> tokens, const ProbabilityPlace& place,
                                     const Names& names) {
    std::vector<std::size_t> words;  // those that are alone between two signs, or as |X| is
    for (std::size_t k = place.open + 1; k < place.close; ++k) {
        const auto ends = [&](std::size_t before, std::size_t behind) {
            return before >= place.open && behind <= place.close &&
                   (before == place.open || is_sign(tokens[before].kind)) &&
                   (behind == place.close || is_sign(tokens[behind].kind));
        };
        const std::size_t bars = bars_around(tokens, k);
        if (tokens[k].kind == TokenKind::Word &&
            (ends(k - 1, k + 1) || (bars > 0 && ends(k - bars - 1, k + 2)))) {
            words.push_back(k);
        }
    }
    const auto first_with = [&](const auto& is_good) -> std::optional<RandomPlace> {
        const auto found = std::ranges::find_if(
            words, [&](std::size_t k) { return is_good(std::string_view(tokens[k].text)); });
        if (found == words.end()) return std::nullopt;
        return RandomPlace{*found, tokens[*found].text};
    };
    if (auto x = first_with([&](std::string_view name) { return is_random(name, names); })) {
        return x;
    }
    if (auto x = first_with([&](std::string_view name) { return can_be_random(name, names); })) {
        return x;
    }
    auto x = first_with(
        [&](std::string_view name) { return names.randoms.contains(with_capital(name)); });
    if (!x && !is_defined("X", names)) {
        x = first_with([](std::string_view name) { return name == "x"; });
    }
    if (x) x->name = with_capital(x->name);
    return x;
}

bool is_random(std::string_view name, const Names& names) {
    return names.randoms.contains(name) || (name == kStandardNormal && !is_defined(name, names));
}

bool can_be_random(std::string_view name, const Names& names) {
    if (is_random(name, names)) return true;
    return is_one_letter(name) && is_capital(name[0]) && !is_defined(name, names);
}

std::string random_name(std::string_view typed) {
    return is_one_letter(typed) ? with_capital(typed) : std::string(typed);
}

const DistributionName* distribution_at(std::span<const Token> tokens, std::size_t word,
                                        const Names& names) {
    if (word < 1 || tokens[word - 1].kind != TokenKind::Tilde ||
        tokens[word].kind != TokenKind::Word || tokens[word + 1].kind != TokenKind::Open) {
        return nullptr;
    }
    const std::string& name = tokens[word].text;
    const DistributionName* found = find_distribution(name);
    if (found != nullptr && !names.functions.contains(name)) return found;
    // Else n(0, 1) is one, but not the b(x + 1) of a fit.
    if (found == nullptr && is_one_letter(name)) found = find_distribution(with_capital(name));
    if (found == nullptr) return nullptr;
    int depth = 0;
    for (std::size_t k = word + 1; tokens[k].kind != TokenKind::End; ++k) {
        if (opens(tokens[k].kind)) ++depth;
        if (closes(tokens[k].kind) && --depth == 0) break;
        if (tokens[k].kind == TokenKind::Comma && depth == 1) return found;  // N(0, 1)
    }
    return nullptr;
}

EndPlaces end_places(std::span<const Token> tokens, const Names& names) {
    std::optional<ProbabilityPlace> place;
    for (std::size_t k = 0; k + 1 < tokens.size() && !place; ++k) place = probability_at(tokens, k);
    if (!place) return {};
    const std::optional<RandomPlace> x = random_in(tokens, *place, names);
    if (!x) return {};
    EndPlaces ends;
    std::size_t start = place->open + 1;
    std::optional<EndPlaces::Place> before;  // the side before the last sign, unless it is X
    TokenKind sign = TokenKind::End;
    bool x_before = false;
    int depth = 0;
    for (std::size_t k = start; k <= place->close; ++k) {
        const TokenKind kind = tokens[k].kind;
        if (k < place->close) {
            if (opens(kind)) ++depth;
            if (closes(kind)) --depth;
            if (depth > 0 || !is_sign(kind)) continue;
        }
        const bool is_x = start <= x->token && x->token < k;
        const EndPlaces::Place side = k > start && !is_x
                                          ? EndPlaces::Place{tokens[start].from, tokens[k - 1].to}
                                          : EndPlaces::Place{};
        if (sign == TokenKind::Equals) {
            ends.from = ends.to = is_x ? before.value_or(EndPlaces::Place{}) : side;
        } else if (sign != TokenKind::End && (is_x || x_before)) {
            const bool rises = sign == TokenKind::Less || sign == TokenKind::LessEqual;
            (is_x == rises ? ends.from : ends.to) =
                is_x ? before.value_or(EndPlaces::Place{}) : side;
        }
        before = side;
        x_before = is_x;
        sign = kind;
        start = k + 1;
    }
    if (bars_around(tokens, x->token) > 0) {  // P(|X| > 2) has only one
        if (ends.to.to == 0) ends.to = ends.from;
        ends.from = {};
    }
    return ends;
}

std::optional<SpecialId> moment_at(std::span<const Token> tokens, std::size_t word,
                                   const Names& names, RandomPlace& x) {
    if (tokens[word].kind != TokenKind::Word || tokens[word + 1].kind != TokenKind::Open ||
        tokens[word + 2].kind != TokenKind::Word) {
        return std::nullopt;
    }
    const auto* moment = std::ranges::find(kMoments, tokens[word].text,
                                           &std::pair<std::string_view, SpecialId>::first);
    const TokenKind behind = tokens[word + 3].kind;
    if (moment == std::end(kMoments) || (behind != TokenKind::Close && behind != TokenKind::End)) {
        return std::nullopt;
    }
    x = {word + 2, tokens[word + 2].text};
    if (names.columns.contains(x.name) && !names.randoms.contains(x.name)) return std::nullopt;
    if (is_random(x.name, names)) return moment->second;
    x.name = with_capital(x.name);
    const bool small =
        names.randoms.contains(x.name) && !names.functions.contains(tokens[word].text);
    return small ? std::optional(moment->second) : std::nullopt;
}

std::size_t first_sign(std::span<const Token> tokens, TokenKind kind) {
    std::size_t k = 0;
    while (tokens[k].kind != TokenKind::End && tokens[k].kind != kind) {
        const auto probability = probability_at(tokens, k);
        if (!probability) {
            ++k;
        } else {
            k = probability->close;
            if (tokens[k].kind == TokenKind::Close) ++k;
        }
    }
    return k;
}

}  // namespace calc::sheet

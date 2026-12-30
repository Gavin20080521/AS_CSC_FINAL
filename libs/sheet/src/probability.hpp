#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "calc/sheet/reader.hpp"
#include "calc/sheet/special.hpp"

namespace calc::sheet {

// Where a line asks about a random variable, as in P(85 < X < 115) and E(X) (docs/07-mac-app.md,
// section 3, step 23).

// The P( ) whose P is the end of the word `word` of the tokens, as in P(X < 3) or 2nP(X < 3). There
// is a <, ≤, >, ≥ or = in it, or a |: P(2, 3) is a point, and the P(t) of P(t) = 100e^(0.02t) a
// function.
struct ProbabilityPlace {
    std::size_t letters = 0;  // 1 for P, 2 for Pr
    std::size_t open = 0;     // the ( behind it
    // The ) that closes it. If there is none, End; or the = of P(X < a = 0.95, whose < is all that
    // this P( ) has.
    std::size_t close = 0;
};
std::optional<ProbabilityPlace> probability_at(std::span<const Token> tokens, std::size_t word);

// How many tokens before the word `name` make it |X| or abs(X): 1 or 2, or 0 if it is not that.
std::size_t bars_around(std::span<const Token> tokens, std::size_t name);

// The X of a P( ): a word alone between its signs, or |X|. That is a random variable of the sheet,
// or else a capital letter that no line defines, or a small letter: the x of P(x < 3) is X.
struct RandomPlace {
    std::size_t token = 0;
    std::string name{};  // "X"
};
std::optional<RandomPlace> random_in(std::span<const Token> tokens, const ProbabilityPlace& place,
                                     const Names& names);

bool is_random(std::string_view name, const Names& names);  // also Z, if nothing defines it
// Also a capital letter that no line defines, such as the X of P(X < 3) before X ~ N(0, 1) is
// there.
bool can_be_random(std::string_view name, const Names& names);

// What a random variable is called whose name was typed: X for x, and X1 for x1.
std::string random_name(std::string_view typed);

// The N of X ~ N(0, 1), if that is the word `word`, or null. Not t(9) if a line defines the
// function t(x): then T ~ t(9) is about that.
const DistributionName* distribution_at(std::span<const Token> tokens, std::size_t word,
                                        const Names& names);

// Where the ends of a P( ) are in the text of its line, in bytes: the 85 and the 115 of
// P(85 < X < 115), also in P(115 > X > 85). For P(X = 3) both are the 3, and for P(|X| < 2) the 2
// is `to`. The same `from` and `to` for one that is not there.
struct EndPlaces {
    struct Place {
        std::size_t from = 0;
        std::size_t to = 0;
    };
    Place from{};
    Place to{};
};
// Of the first P( ) in the tokens.
EndPlaces end_places(std::span<const Token> tokens, const Names& names);

// Mean for the E of E(X), if X, whose place this fills in, is a random variable; or Variance, or
// Deviation.
std::optional<SpecialId> moment_at(std::span<const Token> tokens, std::size_t word,
                                   const Names& names, RandomPlace& x);

}  // namespace calc::sheet

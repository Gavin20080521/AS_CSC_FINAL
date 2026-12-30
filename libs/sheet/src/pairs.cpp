#include "pairs.hpp"

#include <cstddef>
#include <string>
#include <utility>

namespace calc::sheet {
namespace {

// Something in ( ).
struct Group {
    std::vector<std::size_t> commas{};  // those that are inside no other ( )
    std::size_t end = 0;                // the ), or the End of the line if there is none
    bool closed = false;
};

// The one whose ( is tokens[open].
Group group_at(std::span<const Token> tokens, std::size_t open) {
    Group group;
    int depth = 0;
    std::size_t k = open;
    for (; tokens[k].kind != TokenKind::End; ++k) {
        if (opens(tokens[k].kind)) ++depth;
        if (tokens[k].kind == TokenKind::Comma && depth == 1) group.commas.push_back(k);
        if (closes(tokens[k].kind) && --depth == 0) {
            group.closed = true;
            break;
        }
    }
    group.end = k;
    return group;
}

std::vector<Token> part(std::span<const Token> tokens, std::size_t from, std::size_t to) {
    const std::span<const Token> inside = tokens.subspan(from, to - from);
    std::vector<Token> copy(inside.begin(), inside.end());
    copy.push_back({.kind = TokenKind::End, .from = tokens[to].from, .to = tokens[to].from});
    return copy;
}

// The comma of (1,000) or (1,234,567), which people also write in large numbers. In (1,200) it is
// more likely the one of a point.
std::optional<Problem> large_number(std::span<const Token> tokens, const Group& group) {
    const std::string& behind = tokens[group.commas.front() + 1].text;
    const bool large = group.commas.size() > 1 || (behind.size() == 3 && behind[0] == '0');
    return large ? number_with_comma(tokens, group.commas.front()) : std::nullopt;
}

}  // namespace

std::optional<Pairs> read_pairs(std::span<const Token> tokens) {
    if (tokens.front().kind != TokenKind::Open) return std::nullopt;
    std::vector<Pair> pairs;
    const auto stop = [&pairs](Problem problem) {
        return Pairs{.pairs = std::move(pairs), .problem = std::move(problem)};
    };
    for (std::size_t open = 0;;) {
        const Group group = group_at(tokens, open);
        if (pairs.empty() && group.commas.empty()) return std::nullopt;  // (2 + 3)
        const std::size_t next = group.closed ? group.end + 1 : group.end;
        const bool last = tokens[next].kind == TokenKind::End;
        if (!last && tokens[next].kind != TokenKind::Comma) {
            Group after{.end = next, .closed = true};
            if (tokens[next].kind == TokenKind::Open) after = group_at(tokens, next);
            const bool are_two = !group.commas.empty() && (!after.commas.empty() || !after.closed);
            if (pairs.empty() && !are_two) return std::nullopt;  // (1, 2) + 3
            return stop({.message = "Write a comma between two points, as in (1, 2), (3, 4)",
                         .from = tokens[open].from,
                         .to = tokens[after.end].to});
        }
        if (group.commas.size() != 1) {
            if (group.commas.size() > 1) {
                if (const auto problem = large_number(tokens, group)) return stop(*problem);
                if (last && pairs.empty() && group.closed) {
                    Pairs found = stop({.message = "A point has two numbers, as in (2, 3). "
                                                   "A list is written in [ ]",
                                        .from = tokens[open].from,
                                        .to = tokens[next - 1].to});
                    found.list = {tokens[open + 1].from, tokens[group.end - 1].to};
                    return found;
                }
            }
            return stop({.message = "A point has two numbers, as in (2, 3)",
                         .unfinished = group.commas.empty() && !group.closed,
                         .can_wait = group.commas.empty() && !group.closed,
                         .from = tokens[open].from,
                         .to = tokens[next - 1].to});
        }
        if (const auto problem = large_number(tokens, group)) return stop(*problem);
        const std::size_t comma = group.commas.front();
        pairs.push_back(
            {.x = part(tokens, open + 1, comma), .y = part(tokens, comma + 1, group.end)});
        if (last) return Pairs{.pairs = std::move(pairs)};
        open = next + 1;
        if (tokens[open].kind == TokenKind::Open) continue;
        const bool ends = tokens[open].kind == TokenKind::End;
        if (!ends && tokens[open].kind == TokenKind::Word) {  // A(1, 2), B(3, 4)
            return stop({.message = std::string(kNamedPoint)});
        }
        return stop({.message = "After the comma goes another point, as in (1, 2), (3, 4)",
                     .unfinished = ends,
                     .can_wait = ends,
                     .from = tokens[next].from,
                     .to = tokens[next].to});
    }
}

}  // namespace calc::sheet

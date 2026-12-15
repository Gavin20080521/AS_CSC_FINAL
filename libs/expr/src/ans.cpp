#include "calc/expr/ans.hpp"

#include "calc/expr/lexer.hpp"

namespace calc::expr {

bool needs_ans(std::string_view line) {
    const std::size_t first = line.find_first_not_of(" \t");  // spaces may come first (R2)
    if (first == std::string_view::npos) return false;
    const std::string_view rest = line.substr(first);
    // A symbol counts as its ASCII text (step 13): ×2 is Ans×2, but −2 is minus 2, as -2 is.
    if (const Symbol* symbol = starting_symbol(rest)) return needs_ans(symbol->ascii);
    return kOperatorsAfterAns.contains(rest.front()) || rest.starts_with(kStoreArrow) ||
           rest.front() == kToFraction.front();
}

std::string with_ans(std::string_view line) {
    if (!needs_ans(line)) return std::string(line);
    return "Ans" + std::string(line);
}

}  // namespace calc::expr

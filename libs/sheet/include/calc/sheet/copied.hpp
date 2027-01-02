#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/exact.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc/sheet/typed.hpp"

namespace calc::sheet {

// What a line gives to homework in another program (docs/07-mac-app.md, section 3, step 24).

// What a copy of a result is as text. The first is what ⌘C gives: the last number that is seen,
// "4.34932945", or those of all solutions, "-1.414213562, 1.414213562". Then what else there is of
// it: "√681/6". Nothing for a line that has no result; a copy of that one is the line itself.
std::vector<std::string> copied_texts(const Line& line);
// The same for one row of an equation or of points.
std::vector<std::string> copied_texts(const ShownValue& row);

// The text with its decimals rounded to 0, 1, 2, 3 and 4 places: "4", "4.3", "4.35", "4.349" and
// "4.3493". If all of them are below 1, the places count from the first digit that is not 0:
// "0.02", "0.023". Numbers such as 1.5e-7 are written for people: "1.5 × 10⁻⁷". Nothing if the text
// has no decimals, as 21, 1/3 and 30°.
std::vector<std::string> rounded_texts(std::string_view text);

// The cells of one column of a table with `places` decimals. All of them have the same number of
// decimals, but not more than the one with the most has: 0, 0.5 and 1 become 0.0, 0.5 and 1.0.
std::vector<std::string> rounded_cells(std::span<const std::string> cells, std::size_t places);

// The line as it is seen, with its result: 0.17 · 86 = 14.62; and the solutions of an equation
// below it. `typed` is the line as the app shows it. Nothing if it is not finished.
std::optional<Formula> whole_line(const Line& line, const TypedRow& typed);

}  // namespace calc::sheet

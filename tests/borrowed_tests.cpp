// Lines that one sheet takes over from another one: the small window of the app from the sheet in
// the large one (step 24; docs/07-mac-app.md, section 3).

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "calc/expr/trig.hpp"
#include "calc/sheet/borrowed.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc/sheet/table.hpp"
#include "calc_sheet.h"
#include "seed.hpp"

namespace {

using calc::expr::AngleMode;
using calc::sheet::Borrowed;
using calc::sheet::borrowed_lines;
using calc::sheet::lent_lines;
using calc::sheet::LentLine;
using calc::sheet::Line;
using calc::sheet::LineKind;
using calc::sheet::PlacedTable;
using calc::sheet::Sheet;
using calc::sheet::TypedColumn;
using calc::sheet::TypedTable;
using Texts = std::vector<std::string>;

// What a sheet with these lines lends.
std::vector<LentLine> lent(const Texts& texts) {
    return lent_lines(Sheet(texts, AngleMode::Radians));
}
Texts texts_of(const std::vector<LentLine>& lines) {
    Texts texts;
    for (const LentLine& line : lines) texts.push_back(line.text);
    return texts;
}

// What each line borrows. With those lines above it, no name is missing any more.
std::vector<Borrowed> all_borrowed(const Texts& texts, const std::vector<LentLine>& from) {
    return borrowed_lines(Sheet(texts, AngleMode::Radians), {}, AngleMode::Radians, from);
}
std::vector<Texts> borrowed(const Texts& texts, const std::vector<LentLine>& from) {
    std::vector<Texts> all;
    for (const Borrowed& line : all_borrowed(texts, from)) all.push_back(line.texts);
    return all;
}
Line with_borrowed(const Texts& borrowed_texts, const std::string& text) {
    Texts all = borrowed_texts;
    all.push_back(text);
    return Sheet(all, AngleMode::Radians).lines().back();
}

// A sheet about a ball, as it is in the large window.
const Texts kBall{"v0 = 12",
                  "h(t) = v0 t - 4.9t^2",
                  "g(x) = x^2 - 4",
                  "X ~ N(100, 15)",
                  "P(X < q) = 0.95",
                  "y = x^2 + 1",
                  "A = [2, 1; 1, -1]",
                  "L = [3, 5, 8]",
                  "2 + 3",
                  "r = Ans/2",
                  "P = (2, 3)",
                  "w = 3 + 4i",
                  "1/0"};
const Texts kHeight{"v0 = 12", "h(t) = v0 t - 4.9t^2"};

}  // namespace

TEST_CASE("Borrowed lines: what a sheet lends") {
    const std::vector<LentLine> all = lent(kBall);
    // Neither 2 + 3, which has no name, nor r, which is half of the result above it, nor a point,
    // whose name no other line can use, nor lines with a problem.
    CHECK(texts_of(all) == Texts{"v0 = 12", "h(t) = v0 t - 4.9t^2", "g(x) = x^2 - 4",
                                 "X ~ N(100, 15)", "P(X < q) = 0.95", "y = x^2 + 1",
                                 "A = [2, 1; 1, -1]", "L = [3, 5, 8]", "w = 3 + 4i"});
    REQUIRE(all.size() == 9);
    CHECK(all[0].names == Texts{"v0"});
    CHECK(all[0].needs.empty());
    CHECK_FALSE(all[0].function);
    CHECK(all[1].names == Texts{"h"});
    CHECK(all[1].needs == Texts{"v0"});
    CHECK(all[1].function);
    CHECK(all[4].names == Texts{"q"});
    CHECK(all[4].needs == Texts{"X"});
    CHECK(all[5].names == Texts{"y"});

    CHECK(lent({}).empty());
    CHECK(lent({"2 + 3", "x^2 = 2"}).empty());
    // What needs something that is not lent is not lent either, and the last y counts.
    CHECK(texts_of(lent({"3", "a = Ans + 1", "b = 2a", "c = 4"})) == Texts{"c = 4"});
    CHECK(texts_of(lent({"y = x", "y = x^3", "y'"})) == Texts{"y = x^3"});
}

TEST_CASE("Borrowed lines: what a line misses") {
    const std::vector<LentLine> ball = lent(kBall);
    struct Example {
        std::string line;
        Texts borrowed;
    };
    const Example examples[] = {
        {"h(2)", kHeight},
        {"2h(1.5) + 1", kHeight},
        {"h'(2)", kHeight},
        {"int(h(t), t, 0, 2)", kHeight},
        {"max(h(1), h(2))", kHeight},
        {"v0/2", {"v0 = 12"}},
        {"f(x) = v0 x", {"v0 = 12"}},
        {"k = v0^2", {"v0 = 12"}},
        {"x^2 = v0", {"v0 = 12"}},
        {"g(h(1))", {"v0 = 12", "h(t) = v0 t - 4.9t^2", "g(x) = x^2 - 4"}},
        {"P(X < 120)", {"X ~ N(100, 15)"}},
        {"q + 1", {"X ~ N(100, 15)", "P(X < q) = 0.95"}},
        {"y'", {"y = x^2 + 1"}},
        {"y(2)", {"y = x^2 + 1"}},
        {"A^-1", {"A = [2, 1; 1, -1]"}},
        {"mean(L)", {"L = [3, 5, 8]"}},
        {"abs(w)", {"w = 3 + 4i"}},
        // With a name that the other sheet does not have either, too: one is missing less then.
        {"h(2) + k", kHeight},
        // Nothing is missing, or nobody has it.
        {"2 + 3", {}},
        {"", {}},
        {"k + 1", {}},
        {"r", {}},
        {"u(2)", {}},
        {"int(y, 0, 1)", {}},  // the area below the line y, which is 1/2
        {"x^2 + y^2 = 25", {}},
        {"2 +", {}},
        {"h = 3", {}},
        {"h(t) = 5t", {}},
    };
    for (const Example& example : examples) {
        CAPTURE(example.line);
        CHECK(borrowed({example.line}, ball)[0] == example.borrowed);
        if (example.borrowed.empty()) continue;
        const Line line = with_borrowed(example.borrowed, example.line);
        CHECK(line.problem.message == (example.line == "h(2) + k" ? "k is not defined" : ""));
    }
    // Each line of a sheet for itself
    CHECK(borrowed({"v0", "2 + 3", "h(2)"}, ball) == std::vector<Texts>{{"v0 = 12"}, {}, kHeight});
    CHECK(borrowed({"h(2)"}, {}) == std::vector<Texts>{{}});
    CHECK(borrowed({}, ball).empty());
}

TEST_CASE("Borrowed lines: an equation with a function of the other sheet") {
    const std::vector<LentLine> ball = lent(kBall);
    // Alone, h(t) = 0 says that h is 0 everywhere.
    for (const std::string line : {"h(t) = 0", "h(t) = 0, t > 0", "h(t) = v0/4", "h(x) = 1"}) {
        CAPTURE(line);
        CHECK(borrowed({line}, ball)[0] == kHeight);
        CHECK(with_borrowed(kHeight, line).kind == LineKind::Equation);
    }
    CHECK(with_borrowed(kHeight, "h(t) = 0, t > 0").result_text == "t = 2.448979592");
    CHECK(borrowed({"h(x) = g(x)"}, ball)[0] ==
          Texts{"v0 = 12", "h(t) = v0 t - 4.9t^2", "g(x) = x^2 - 4"});
    // h(2) is no longer 0 then, and that is right.
    CHECK(borrowed({"h(t) = 0", "h(2)", "Ans + 1"}, ball) == std::vector<Texts>{kHeight, {}, {}});
    // But here it is another h.
    CHECK(borrowed({"h(t) = v0 t + 2"}, ball)[0] == Texts{"v0 = 12"});
    CHECK(borrowed({"h(t) = t^3"}, ball)[0].empty());
    CHECK(borrowed({"h(t) ="}, ball)[0].empty());
    CHECK(borrowed({"n(t) = 0"}, ball)[0].empty());
}

TEST_CASE("Borrowed lines: names that both sheets have") {
    const std::vector<LentLine> ball = lent(kBall);
    // With another v0, h would be another function.
    CHECK(borrowed({"v0 = 5", "h(2)"}, ball)[1].empty());
    CHECK(borrowed({"h(2)", "v0 = 5"}, ball)[0].empty());
    // With the same one it is enough to take over h.
    CHECK(borrowed({"v0 = 12", "h(2)"}, ball)[1] == Texts{"h(t) = v0 t - 4.9t^2"});
    CHECK(borrowed({"h(t) = 5t", "h(2) + v0"}, ball)[1] == Texts{"v0 = 12"});
    // The same h is here, but without its v0.
    CHECK(borrowed({"h(t) = v0 t - 4.9t^2", "k(t) = h'(t)", "h(2)"}, ball) ==
          std::vector<Texts>{{"v0 = 12"}, {}, {}});
    const std::vector<LentLine> slope = lent({"a = 2", "f(x) = a x", "g(x) = f'(x)"});
    CHECK(borrowed({"f(x) = a x", "g(3)"}, slope) ==
          std::vector<Texts>{{"a = 2"}, {"a = 2", "g(x) = f'(x)"}});
    // ab is a b here. It must not become 5 because another line takes over ab = 5 and c.
    const std::vector<LentLine> product = lent({"ab = 5", "c = ab + 1"});
    CHECK(borrowed({"a = 2", "b = 3", "ab", "c"}, product) == std::vector<Texts>{{}, {}, {}, {}});
    CHECK(borrowed({"c"}, product)[0] == Texts{"ab = 5", "c = ab + 1"});
}

TEST_CASE("Borrowed lines: where they go") {
    const std::vector<LentLine> ball = lent(kBall);
    const auto place = [&ball](const Texts& texts, std::size_t i) {
        const Borrowed line = all_borrowed(texts, ball)[i];
        CHECK_FALSE(line.texts.empty());
        return line.place;
    };
    CHECK(place({"h(2)"}, 0) == 0);
    CHECK(place({"2 + 3", "h(2)"}, 1) == 1);
    CHECK(place({"2 + 3", "", "h(2) + 1", "Ans + 1"}, 2) == 2);
    // An Ans must not become v0. That of h(2) + Ans is 5, and so is the one below a curve.
    CHECK(place({"1", "2 + 3", "h(2) + Ans"}, 2) == 1);
    CHECK(place({"1", "+ 4", "h(2) + Ans"}, 2) == 0);
    CHECK(place({"2 + 3", "f(x) = v0 x", "Ans + 1"}, 1) == 0);
    CHECK(all_borrowed({"h(2) + Ans"}, ball)[0].texts.empty());  // there is no Ans
    CHECK(all_borrowed({"", "", "h(2)"}, ball)[2].place == 2);
    // Below h(t) = 0, the other h would be the equation.
    CHECK(place({"2 + 3", "h(t) = 0", "g(x) = h(x)"}, 1) == 1);
    CHECK(place({"2 + 3", "h(t) = 0", "g(x) = h(x)"}, 2) == 1);
}

// In the order in which they are written, with the numbers of the lines
std::string listed(const Texts& texts) {
    std::string all;
    for (std::size_t i = 0; i < texts.size(); ++i) all += std::format("\n  {}: {}", i, texts[i]);
    return all;
}

Texts names_of(const Texts& texts) {
    Texts names;
    const Sheet sheet(texts, AngleMode::Radians);
    for (const Line& line : sheet.lines()) {
        names.push_back(line.name);
        names.insert(names.end(), line.letters.begin(), line.letters.end());
    }
    std::erase(names, "");
    return names;
}

// Which lines of a sheet need one of the names, also through other lines.
std::vector<bool> lines_with(Texts names, const Sheet& sheet) {
    std::vector<bool> found(sheet.lines().size(), false);
    for (std::size_t round = 0; round < found.size(); ++round) {
        for (std::size_t i = 0; i < found.size(); ++i) {
            const Line& line = sheet.lines()[i];
            for (const std::string& name : line.needs) {
                if (!std::ranges::contains(names, name)) continue;
                found[i] = true;
                names.push_back(line.name);
                names.insert(names.end(), line.letters.begin(), line.letters.end());
            }
            if (line.ans_line && found[*line.ans_line]) found[i] = true;
        }
    }
    return found;
}

TEST_CASE("Borrowed lines: between random sheets, nothing else changes") {
    const Texts lines{"a = 2",
                      "a = 5",
                      "b = a + 1",
                      "b = 3",
                      "ab = 7",
                      "c = ab + 1",
                      "f(x) = a x",
                      "f(x) = x^2 - 1",
                      "f(t) = b t + c",
                      "g(x) = f(x)/2",
                      "g(x) = f'(x)",
                      "h(x) = g(x) + f(2)",
                      "y = x^2",
                      "y = a x",
                      "L = [a, b]",
                      "L = [1, 2, 3]",
                      "A = [2, 1; 1, a]",
                      "X ~ N(a, b)",
                      "P(X < q) = 0.9",
                      "k = Ans + 1",
                      "2 + 3",
                      "",
                      "1/0",
                      "x^2 = b"};
    const Texts uses{"a",
                     "b + 1",
                     "ab",
                     "c/2",
                     "f(2)",
                     "f'(1)",
                     "g(3)",
                     "h(1)",
                     "y(2)",
                     "y'",
                     "mean(L)",
                     "A^-1",
                     "P(X > 1)",
                     "q",
                     "k",
                     "f(x) = 0",
                     "f(x) = g(x)",
                     "g(t) = 1",
                     "+ 2",
                     "Ans + a",
                     "f(Ans)",
                     "x = a",
                     "a x = b",
                     "u + 1",
                     "sum(L) + Ans",
                     "2f(",
                     "int(f(x), 0, 1)",
                     "a = f(3)",
                     "x + y = b"};
    std::mt19937_64 random(test_seed(20270102));
    const auto choose = [&random](const Texts& all) {
        return all[std::uniform_int_distribution<std::size_t>(0, all.size() - 1)(random)];
    };
    const auto describe = [](const Line& line) {
        return line.problem.message.empty() ? line.result_text : "problem: " + line.problem.message;
    };
    int taken = 0;
    for (int round = 0; round < 3000; ++round) {
        Texts large(1 + random() % 6);
        for (std::string& text : large) text = choose(lines);
        Texts small(1 + random() % 4);
        for (std::string& text : small) text = choose(random() % 4 == 0 ? lines : uses);
        INFO("large:" << listed(large) << "\nsmall:" << listed(small));

        // What is lent says the same without the other lines.
        const Sheet whole(large, AngleMode::Radians);
        const std::vector<LentLine> all = lent_lines(whole);
        const Sheet alone(texts_of(all), AngleMode::Radians);
        for (std::size_t k = 0; k < all.size(); ++k) {
            INFO("lent: " << all[k].text);
            CHECK(alone.lines()[k].problem.message == "");
        }

        const Sheet before(small, AngleMode::Radians);
        const std::vector<Borrowed> found = borrowed_lines(before, {}, AngleMode::Radians, all);
        REQUIRE(found.size() == small.size());
        for (std::size_t i = 0; i < small.size(); ++i) {
            if (found[i].texts.empty()) continue;
            ++taken;
            REQUIRE(found[i].place <= i);
            Texts texts = small;
            texts.insert(texts.begin() + static_cast<std::ptrdiff_t>(found[i].place),
                         found[i].texts.begin(), found[i].texts.end());
            const Sheet after(texts, AngleMode::Radians);
            INFO("for line " << i << ":" << listed(texts));
            const Texts names = names_of(found[i].texts);
            const std::vector<bool> changes = lines_with(names, before);
            const bool has_equation =
                std::ranges::any_of(before.lines(), [&names](const Line& line) {
                    return std::ranges::contains(names, line.name);  // h(t) = 0 is one now
                });
            for (std::size_t k = 0; k < texts.size(); ++k) {
                const bool is_new =
                    k >= found[i].place && k < found[i].place + found[i].texts.size();
                const std::size_t old = k < found[i].place ? k : k - found[i].texts.size();
                INFO("line " << k << " is now: " << describe(after.lines()[k]));
                // An Ans is still the result of the same line, and not that of a new one.
                std::optional<std::size_t> ans =
                    is_new ? std::nullopt : before.lines()[old].ans_line;
                if (ans && !has_equation && !before.lines()[*ans].result_text.empty()) {
                    if (*ans >= found[i].place) *ans += found[i].texts.size();
                    CHECK(after.lines()[k].ans_line == ans);
                }
                if (!is_new && old == i && after.lines()[k].ans_line) {
                    const std::size_t now = *after.lines()[k].ans_line;
                    CHECK((now < found[i].place || now >= found[i].place + found[i].texts.size()));
                }
                if (is_new) {
                    CHECK(after.lines()[k].problem.message == "");
                } else if (old != i && !changes[old] && !before.lines()[old].result_text.empty()) {
                    CHECK(after.lines()[k].result_text == before.lines()[old].result_text);
                }
            }
        }
    }
    CHECK(taken > 500);
}

TEST_CASE("Borrowed lines: what tables and fits say") {
    const auto table = std::make_shared<const TypedTable>(
        std::vector<TypedColumn>{{"t (s)", {"0", "1", "2", "3", ""}},
                                 {"v (m/s)", {"2", "4.5", "6.5", "9", ""}},
                                 {"2v", {}},
                                 {"n", {"1", "", "3", "4"}},
                                 {"who", {"Ann", "Bo", "Cy", "Di"}}});
    const std::vector<PlacedTable> placed{{.line = 0, .typed = table}};
    const Sheet sheet({"", "v = m t + b", "k = 2m"}, AngleMode::Radians, placed);
    REQUIRE(sheet.lines()[1].problem.message.empty());
    const std::vector<LentLine> all = lent_lines(sheet);
    CHECK(texts_of(all) == Texts{"m = 2.3", "b = 2.05", "v(t) = 2.3t + 2.05", "k = 2m",
                                 "t = [0, 1, 2, 3]", "v = [2, 4.5, 6.5, 9]"});
    CHECK(borrowed({"m + 1"}, all)[0] == Texts{"m = 2.3"});
    CHECK(borrowed({"k"}, all)[0] == Texts{"m = 2.3", "k = 2m"});
    // v(6) is the curve, and v are the numbers.
    CHECK(borrowed({"v(6)"}, all)[0] == Texts{"v(t) = 2.3t + 2.05"});
    CHECK(borrowed({"mean(v)"}, all)[0] == Texts{"v = [2, 4.5, 6.5, 9]"});
    CHECK(borrowed({"n + 1"}, all)[0].empty());
    CHECK(borrowed({"who"}, all)[0].empty());

    // A table in the sheet that borrows
    const Sheet small({"", "h(2)", "mean(t)"}, AngleMode::Radians, placed);
    const std::vector<Borrowed> found =
        borrowed_lines(small, placed, AngleMode::Radians, lent(kBall));
    CHECK(found[0].texts.empty());
    CHECK(found[1].texts == kHeight);
    CHECK(found[2].texts.empty());

    // A fit whose curve is y
    const auto points = std::make_shared<const TypedTable>(
        std::vector<TypedColumn>{{"x", {"0", "1", "2"}}, {"y", {"1", "3", "5"}}});
    const Sheet line({"", "y = m x + b"}, AngleMode::Radians, {{.line = 0, .typed = points}});
    CHECK(borrowed({"y(10)"}, lent_lines(line))[0] == Texts{"y = 2x + 1"});
}

TEST_CASE("Borrowed lines: through the C interface") {
    const auto make = [](std::vector<const char*> texts) {
        return calc_sheet_create(texts.data(), texts.size(), false, nullptr, 0, nullptr);
    };
    CalcSheet* const large = make({"v0 = 12", "h(t) = v0 t - 4.9t^2"});
    CalcSheet* const small = make({"1", "h(2) + Ans", "2 + 3"});
    std::size_t place = 0;
    const auto of_line = [small, &place](std::size_t i) {
        std::size_t count = 0;
        const char* const* const texts = calc_sheet_borrowed(small, i, &count, &place);
        return Texts(texts, texts + count);
    };
    CHECK(of_line(1).empty());  // not looked for yet
    calc_sheet_borrow(small, large);
    CHECK(of_line(1) == kHeight);
    CHECK(place == 0);
    CHECK(of_line(2).empty());
    CHECK(place == 2);
    CHECK(of_line(7).empty());
    calc_sheet_borrow(small, small);
    CHECK(of_line(1).empty());
    calc_sheet_destroy(small);
    calc_sheet_destroy(large);
}

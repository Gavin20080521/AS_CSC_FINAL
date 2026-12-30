// A mistake in Calc that ends with an exception costs one line or one key, not the app.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "calc/sheet/editor.hpp"
#include "calc/sheet/guarded.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc/sheet/table.hpp"

namespace {

using calc::expr::AngleMode;
using calc::sheet::change_guarded;
using calc::sheet::Editor;
using calc::sheet::guarded;
using calc::sheet::guarded_sheet;
using calc::sheet::GuardedSheet;
using calc::sheet::LineKind;
using calc::sheet::PlacedTable;
using calc::sheet::Sheet;
using calc::sheet::TypedColumn;
using calc::sheet::TypedTable;
using Texts = std::vector<std::string>;

struct Counted {
    GuardedSheet made;
    int calculations = 0;
};

// A sheet with a mistake: a line or a heading with "bad" in it ends with an exception, and so does
// a "one" together with a "two".
Counted sheet_with_mistakes(const Texts& lines, const std::vector<PlacedTable>& tables = {}) {
    int calculations = 0;
    GuardedSheet made = guarded_sheet(
        lines, tables, [&](const Texts& some, const std::vector<PlacedTable>& some_tables) {
            ++calculations;
            const auto has = [&](const std::string& word) {
                return std::ranges::any_of(
                    some, [&](const std::string& line) { return line.contains(word); });
            };
            for (const PlacedTable& table : some_tables) {
                for (const TypedColumn& column : table.typed->columns()) {
                    if (column.heading == "bad") throw std::out_of_range("a mistake");
                }
            }
            if (has("bad") || (has("one") && has("two"))) throw std::length_error("a mistake");
            return Sheet(some, AngleMode::Radians, some_tables);
        });
    return {std::move(made), calculations};
}

}  // namespace

TEST_CASE("Guarded: a line that leads to an exception does not take the others with it") {
    const Counted good = sheet_with_mistakes({"a = 2", "b = a + 1"});
    CHECK(good.made.lines.empty());
    CHECK(good.calculations == 1);

    const Counted bad = sheet_with_mistakes({"bad", "a = 2", "bad + 1", "b = a + 1", "3bad"});
    CHECK(bad.made.lines == std::vector<std::size_t>{0, 2, 4});
    REQUIRE(bad.made.sheet.lines().size() == 5);
    CHECK(bad.made.sheet.lines()[0].kind == LineKind::Empty);
    CHECK(bad.made.sheet.lines()[3].value == 3);

    // Of two that do not go together, the upper one stays.
    CHECK(sheet_with_mistakes({"a = 2", "two = 2", "b = 3", "one = 1"}).made.lines ==
          std::vector<std::size_t>{3});

    Texts many(1000, "1 + 1");
    many[700] = "bad";
    const Counted long_sheet = sheet_with_mistakes(many);
    CHECK(long_sheet.made.lines == std::vector<std::size_t>{700});
    CHECK(long_sheet.calculations <= 13);
}

TEST_CASE("Guarded: nor does a table") {
    const auto table = [](const std::string& heading) {
        return std::make_shared<const TypedTable>(std::vector<TypedColumn>{
            {.heading = "t", .cells = {"1", "2"}}, {.heading = heading, .cells = {"3", "5"}}});
    };
    const Counted made =
        sheet_with_mistakes({"", "", "mean(v)", "bad"},
                            {{.line = 0, .typed = table("bad")}, {.line = 1, .typed = table("v")}});
    CHECK(made.made.tables == std::vector<std::size_t>{0});
    CHECK(made.made.lines == std::vector<std::size_t>{3});
    REQUIRE(made.made.sheet.tables().size() == 2);
    CHECK(made.made.sheet.tables()[0].columns().size() == 2);
    CHECK(made.made.sheet.tables()[0].rows() == 0);
    CHECK(made.made.sheet.lines()[2].value == 4);
}

TEST_CASE("Guarded: a key that leads to an exception changes nothing") {
    Editor editor("x+1");
    CHECK_FALSE(change_guarded(editor, [](Editor& changed) -> bool {
        changed.type("2");
        throw std::out_of_range("a mistake");
    }));
    CHECK(editor.text() == "x+1");
    CHECK(change_guarded(editor, [](Editor& changed) { return changed.type("2"); }));
    CHECK(editor.text() == "x+12");

    const auto fails = []() -> int { throw std::out_of_range("a mistake"); };
    CHECK(guarded(fails) == 0);
    CHECK(guarded(fails, 7) == 7);
    CHECK(guarded([] { return 3; }, 7) == 3);
}

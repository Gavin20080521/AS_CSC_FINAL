// Tables that are pasted (docs/07-mac-app.md, section 3, step 22).
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <string>
#include <vector>

#include "calc/sheet/pasted.hpp"

namespace {

// "t: 0 1 2 | v: 0.3 1.2 2.3", or "no table".
std::string pasted(const std::string& text) {
    const auto table = calc::sheet::read_pasted_table(text);
    if (!table) return "no table";
    std::string all;
    for (const auto& column : table->columns) {
        if (!all.empty()) all += " | ";
        all += column.heading + ":";
        for (const std::string& cell : column.cells) all += " " + (cell.empty() ? "_" : cell);
    }
    return all;
}

}  // namespace

TEST_CASE("Table: pasted from a spreadsheet, a file or a page") {
    CHECK(pasted("t (s)\tv (m/s)\n0\t0.31\n0.5\t1.22\n") == "t (s): 0 0.5 | v (m/s): 0.31 1.22");
    CHECK(pasted("0\t0.31\r\n0.5\t1.22\r\n1\t2.28") == ": 0 0.5 1 | : 0.31 1.22 2.28");
    CHECK(pasted("t,v\n0,0.31\n0.5,1.22") == "t: 0 0.5 | v: 0.31 1.22");
    CHECK(pasted("1, 2\n3, 4") == ": 1 3 | : 2 4");
    CHECK(pasted("0 0.31\n0.5  1.22\n 1 2.28") == ": 0 0.5 1 | : 0.31 1.22 2.28");
    CHECK(pasted("| t | v |\n|---|---|\n| 0 | 0.31 |\n| 1 | 2 |") == "t: 0 1 | v: 0.31 2");
    CHECK(pasted("x\ty\n1\t\n\t2\n3\t4") == "x: 1 _ 3 | y: _ 2 4");
    CHECK(pasted("\"Height, m\",t\n\"1,250.5\",3\n2,4") == "Height, m: 1250.5 2 | t: 3 4");
    CHECK(pasted("\"a\nb\"\tc\n1\t2\n3\t4") == "a b: 1 3 | c: 2 4");
    CHECK(pasted("x\ty\npi/6\t1/2\npi/3\tsqrt(3)/2") == "x: pi/6 pi/3 | y: 1/2 sqrt(3)/2");
    CHECK(pasted("x\ty\n−1.5\t2.5E+03\n+2\t−0.1") == "x: −1.5 +2 | y: 2.5E+03 −0.1");
}

TEST_CASE("Table: what a comma is, the whole table shows") {
    CHECK(pasted("t\tv\n0,5\t1,22\n1,0\t2,28") == "t: 0.5 1.0 | v: 1.22 2.28");
    CHECK(pasted("t;v\n0,5;1.234,5\n1,0;2,28") == "t: 0.5 1.0 | v: 1234.5 2.28");
    CHECK(pasted("a\tb\n1,234\t0.5\n12,345,678\t2.5") == "a: 1234 12345678 | b: 0.5 2.5");
    CHECK(pasted("a\tb\n1,234\t5\n2,345\t6") == "a: 1234 2345 | b: 5 6");
    CHECK(pasted("a\tb\n1,234\t0,567\n2,345\t0,7") == "a: 1.234 2.345 | b: 0.567 0.7");
    CHECK(pasted("a\tb\n1 234,5\t5\n12 345,25\t6") == "a: 1234.5 12345.25 | b: 5 6");
    CHECK(pasted("a\tb\n1 234 567\t5\n12'345.5\t6") == "a: 1234567 12345.5 | b: 5 6");
    CHECK(pasted("0,5 1,22\n1,0 2,28") == ": 0.5 1.0 | : 1.22 2.28");
}

TEST_CASE("Table: headings, units and tables that lie on their side") {
    CHECK(pasted("t\tv\ns\tm/s\n0\t0.31\n0.5\t1.22") == "t (s): 0 0.5 | v (m/s): 0.31 1.22");
    CHECK(pasted("t\tn\n(s)\t\n0\t3\n0.5\t4") == "t (s): 0 0.5 | n: 3 4");
    CHECK(pasted("Results\t\t\nt\tv\ta\n0\t1\t2\n1\t2\t3") == "t: 0 1 | v: 1 2 | a: 2 3");
    CHECK(pasted("t\t0\t0.5\t1\nv\t0.31\t1.22\t2.28") == "t: 0 0.5 1 | v: 0.31 1.22 2.28");
    CHECK(pasted("0 0.5 1 1.5\n0.31 1.22 2.28 3.16") == ": 0 0.5 1 1.5 | : 0.31 1.22 2.28 3.16");
    CHECK(pasted("Mercury 0.39 0.24\nVenus 0.72 0.62\nEarth 1 1") ==
          ": Mercury Venus Earth | : 0.39 0.72 1 | : 0.24 0.62 1");
    CHECK(pasted("Month\t2020\t2021\nJan\t5\t6\nFeb\t7\t8") ==
          "Month: Jan Feb | 2020: 5 7 | 2021: 6 8");
    CHECK(pasted("T\t1\t2\n0\t5.1\t5.2\n10\t6.1\t6") == "T: 0 10 | 1: 5.1 6.1 | 2: 5.2 6");
    CHECK(pasted("1 2 3\n4 5 6") == ": 1 4 | : 2 5 | : 3 6");
    // A cell that is no number stays: the table shows that something is wrong with it.
    CHECK(pasted("t\tv\n0\t0.31\n0.5\tabout 1\n1\tn/a") == "t: 0 0.5 1 | v: 0.31 about 1 n/a");
}

TEST_CASE("Table: one column of numbers") {
    CHECK(pasted("1\n2\n3") == ": 1 2 3");
    CHECK(pasted("score\n72\n85\n64") == "score: 72 85 64");
    CHECK(pasted("v\nm/s\n1\n2.5\n-3") == "v (m/s): 1 2.5 -3");
    CHECK(pasted("1\t\n2\t\n3\t") == ": 1 2 3");  // another column of the spreadsheet is empty
    CHECK(pasted("72\nn/a\n85\n64") == ": 72 n/a 85 64");
    CHECK(pasted("1,000\n2,000\n3,000") == ": 1000 2000 3000");
    CHECK(pasted("score\n1,250\n2,500\n12,000") == "score: 1250 2500 12000");
    // Two columns, as in 1,2 and 3,4
    CHECK(pasted("1,234\n2,345\n3,456") == ": 1 2 3 | : 234 345 456");
    // These are lines of the sheet.
    CHECK(pasted("1\n2") == "no table");
    CHECK(pasted("1/2\n1/3\n1/4") == "no table");
    CHECK(pasted("y = 2x\n1\n2\n3") == "no table");
    CHECK(pasted("1\n2\n3\n4 + 5") == "no table");
    CHECK(pasted("score\n72\n85") == "no table");
    CHECK(pasted("1\n\n2") == "no table");
}

TEST_CASE("Table: what is pasted as lines") {
    CHECK(pasted("0,5\n1,25\n") == ": 0 1 | : 5 25");  // as in 1,2 and 3,4
    CHECK(pasted("1.5\t2.5") == "no table");
    CHECK(pasted("2 + 3\n4 + 5") == "no table");
    CHECK(pasted("5 - 3\n7 - 2") == "no table");
    CHECK(pasted("y = x^2\nf(x) = 2x") == "no table");
    CHECK(pasted("a = 2, b\nc = 4, d") == "no table");
    CHECK(pasted("max(1,2)\nmax(3,4)") == "no table");
    CHECK(pasted("(1, 2), (3, 4)\n(5, 6), (7, 8)") == "no table");
    CHECK(pasted("the quick fox\njumps over dogs") == "no table");
    CHECK(pasted("") == "no table");
}

TEST_CASE("Table: pasted into a cell") {
    using Cells = std::vector<std::vector<std::string>>;
    CHECK(calc::sheet::read_pasted_cells("1.5") == Cells{{"1.5"}});
    CHECK(calc::sheet::read_pasted_cells("1,5\n2,5\n") == Cells{{"1", "5"}, {"2", "5"}});
    CHECK(calc::sheet::read_pasted_cells("0,5\t1\n2") == Cells{{"0.5", "1"}, {"2", ""}});
    CHECK(calc::sheet::read_pasted_cells("a + 1") == Cells{{"a + 1"}});
    CHECK(calc::sheet::read_pasted_cells("") == Cells{{""}});
}

TEST_CASE("Table: a very long one is cut off") {
    std::string text = "x\ty\n";
    for (int k = 0; k < 10050; ++k) {
        text += std::to_string(k) + "\t" + std::to_string(2 * k) + "\n";
    }
    const auto table = calc::sheet::read_pasted_table(text);
    REQUIRE(table);
    CHECK(table->columns[1].cells.size() == 10000);
    CHECK(table->columns[1].cells.back() == "19998");
    CHECK(table->rows_left_out == 50);
}

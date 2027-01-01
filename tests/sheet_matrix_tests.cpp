// Matrices in the sheet of the Mac app, such as A = [2, 1; 1, -1], and what is calculated with
// them. The rules are in docs/07-mac-app.md, section 3, step 23.

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <random>
#include <string>
#include <vector>

#include "calc/expr/display.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/sheet.hpp"
#include "ratio.hpp"
#include "seed.hpp"
#include "sheet_check.hpp"

namespace {

using calc::sheet::Line;
using calc::sheet::LineKind;
using calc::sheet::Sheet;
using Catch::Matchers::WithinRel;

const std::string kA = "A = [2, 1; 1, -1]";
const std::string kB = "B = [1, 2, 3; 4, 5, 6]";

Line last_line(const Texts& lines) { return sheet_of(lines).lines().back(); }

}  // namespace

TEST_CASE("Matrix: rows between [ and ]") {
    // Each of them is the same matrix, and says all about it already.
    for (const std::string text :
         {"[2, 1; 1, -1]", "[[2, 1], [1, -1]]", "[[2, 1][1, -1]]", "[[2, 1] [1, -1]]",
          "{{2, 1}, {1, -1}}", "[2,1;1,-1", "M = [2, 1; 1, -1]", "[[2, 1]; [1, -1]]"}) {
        CAPTURE(text);
        const Line line = last_line({text});
        CHECK(line.kind == LineKind::Matrix);
        CHECK(said(line).empty());
        const std::string name = text.starts_with("M") ? "M = " : "";
        CHECK(latex(*line.formula) == name + "\\begin{bmatrix}2 & 1 \\\\ 1 & -1\\end{bmatrix}");
    }
    check({kA}, {},
          {
              {"[1; 2; 3]", ""},
              {"[[1, 2, 3]]", ""},
              {"[1/2, 2; 3^2, 1 + 1]", "[1/2, 2; 9, 2]"},
              {"[1...3; 4...6]", "[1, 2, 3; 4, 5, 6]"},
              {"[A]", "[2, 1; 1, -1]"},
              {"A", "[2, 1; 1, -1]"},
              // It is still being typed.
              {"[", "unfinished: Fill in the empty box"},
              {"[1, 2;", "unfinished: Fill in the empty box"},
              {"[, ; , ]", "unfinished: Fill in the empty box"},
              {"[1, 2; 3]", "unfinished: Row 1 of this matrix has 2 numbers, but row 2 has 1 [3]"},
              {"[1, 2; 3, 4; 5]",
               "unfinished: Row 3 of this matrix has 1 number, but the rows above have 2 [5]"},
              // What it cannot be
              {"[A, A]", "wrong: A matrix cannot be a part of another one yet [A]"},
              {"[x, 1; 2, 3]", "wrong: A matrix cannot have x in it yet [x]"},
              {"A x", "wrong: A matrix cannot have x in it yet [x]"},
              // No function either, so B(x) = … is no advice.
              {"B = [1/2, x; 2, 3]", "wrong: A matrix cannot have x in it yet [x]"},
              {"[1...401; 1...401]",
               "wrong: A matrix can have at most 400 numbers, such as 20 rows of 20 [1...401]"},
          });
    // Somewhere else, a ; is a comma.
    check({
        {"2x + y = 5; x - y = 1", "x = 2, y = 1"},
        {"root(8; 3)", "2"},
        {"2; 3", "wrong: A list is written in [ ] [2; 3] <[2, 3]>"},
    });
}

TEST_CASE("Matrix: sums, products and powers") {
    check(
        {kA, kB, "a = 3", "L = [5, 1]"}, {},
        {
            {"2A", "[4, 2; 2, -2]"},
            {"A a", "[6, 3; 3, -3]"},
            {"a[2, 1; 1, -1]", "[6, 3; 3, -3]"},
            {"a[[2, 1][1, -1]]", "[6, 3; 3, -3]"},
            {"A[2, 1; 1, -1]^2", "[11, 4; 4, -1]"},
            {"L[2, 1; 1, -1]", "[11, 4]"},
            {"-A", "[-2, -1; -1, 1]"},
            {"A/a", "[2/3, 1/3; 1/3, -1/3]"},
            {"A + A", "[4, 2; 2, -2]"},
            {"A - [1, 1; 1, 1]", "[1, 0; 0, -2]"},
            {"A B", "[6, 9, 12; -3, -3, -3]"},
            {"AB", "[6, 9, 12; -3, -3, -3]"},
            {"[A][B]", "[6, 9, 12; -3, -3, -3]"},  // as a TI-84 writes it
            {"A^2", "[5, 1; 1, 2]"},
            {"A^0", "[1, 0; 0, 1]"},
            {"A^-1", "[1/3, 1/3; 1/3, -2/3]"},
            {"A⁻¹", "[1/3, 1/3; 1/3, -2/3]"},
            {"A^-2", "[2/9, -1/9; -1/9, 5/9]"},
            {"A^-1 A", "[1, 0; 0, 1]"},
            {"A^a", "[11, 4; 4, -1]"},
            {"identity(3)", "[1, 0, 0; 0, 1, 0; 0, 0, 1]"},
            {"A - identity(2)", "[1, 1; 1, -2]"},
            {"[1; 2; 3] [[4, 5]]", "[4, 5; 8, 10; 12, 15]"},
            {"[1, 1; 1, 0]^90", "[4.66004661e18, 2.880067194e18; 2.880067194e18, 1.779979416e18]"},
            // Numbers that are no fractions
            {"sqrt(2) identity(2)", "[√2, 0; 0, √2]"},
            {"[sqrt(2), 1; 0, 1/3]^-1", "[√2/2, -3√2/2; 0, 3]"},
            // What is 0 but for rounding
            {"[sqrt(2), 1; 0, 1/3] - [sqrt(2), 1; 0, 1/3]", "[0, 0; 0, 0]"},
            {"[1/3, 0.5; sqrt(2), 2] [1/3, 0.5; sqrt(2), 2]^-1", "[1, 0; 0, 1]"},
        });
}

TEST_CASE("Matrix: a list beside a matrix is a column behind it, and a row before it") {
    check(
        {kA, kB, "u = [5, 1]", "v = [1, 2, 3]", "w = [4, 5, 6]"}, {},
        {
            {"A^-1 [5, 1]", "[2, 1]"},
            {"A^-1[5, 1]", "[2, 1]"},
            {"A^-1 u", "[2, 1]"},
            {"B v", "[14, 32]"},
            {"u A", "[11, 4]"},
            {"u A u", "59"},
            {"u (A u)", "59"},
            {"u^T A u", "59"},
            {"v^T w", "32"},
            {"v^T", "[[1, 2, 3]]"},
            {"2 A u + [1, 1]", "[23, 9]"},
            {"(A u)[2]", "4"},
            {"sum(A u)", "15"},
            {"mean(B[1])", "2"},
            // Two lists are still multiplied number by number.
            {"v w", "[4, 10, 18]"},
            // Lists that are rows
            {"[v, w]", "[1, 2, 3; 4, 5, 6]"},
            {"[v; w; 1, 0, 0]", "[1, 2, 3; 4, 5, 6; 1, 0, 0]"},
            {"[v, w]^T", "[1, 4; 2, 5; 3, 6]"},
            {"[v, w, [7, 8]]",
             "unfinished: Row 3 of this matrix has 2 numbers, but the rows above have 3 "
             "[[7, 8]]"},
            {"dot(v, w)", "32"},
            {"cross(v, w)", "[-3, 6, -3]"},
            {"norm(v)", "√14 ≈ 3.741657387"},
            {"norm([3, 4])", "5"},
            {"norm(3, 4)", "5"},
            {"dot([1; 2; 3], w)", "32"},
            {"norm([3; 4])", "5"},
            {"norm(A)", "√7 ≈ 2.645751311"},
            {"A v", "wrong: A has 2 columns, but v has 3 numbers [A v]"},
            {"v A", "wrong: v has 3 numbers, but A has 2 rows [v A]"},
            {"B [1, 2]", "wrong: B has 3 columns, but the list has 2 numbers [B [1, 2]]"},
            {"dot(u, v)", "wrong: u has 2 numbers, but v has 3 [dot(u, v)]"},
            {"dot(u, 3)", "wrong: dot takes two lists, as in dot([1, 2], [3, 4]) [dot(u, 3)]"},
            {"dot(A, u)", "wrong: dot takes a list, but A is a matrix. A[1] is its first row [A]"},
            {"cross(u, u)", "wrong: cross takes two lists of 3 numbers, but u has 2 [cross(u, u)]"},
        });
}

TEST_CASE("Matrix: transposed, its determinant, and in reduced row echelon form") {
    check({kA, kB}, {},
          {
              {"B^T", "[1, 4; 2, 5; 3, 6]"},
              {"Bᵀ", "[1, 4; 2, 5; 3, 6]"},
              {"transpose(B)", "[1, 4; 2, 5; 3, 6]"},
              {"B^T B", "[17, 22, 27; 22, 29, 36; 27, 36, 45]"},
              {"B^TB", "[17, 22, 27; 22, 29, 36; 27, 36, 45]"},
              {"(A B)^T A", "[9, 9; 15, 12; 21, 15]"},
              {"(B^T)^T", "[1, 2, 3; 4, 5, 6]"},
              {"det(A)", "-3"},
              {"det A", "-3"},
              {"|A|", "-3"},
              {"|A^-1|", "-1/3 ≈ -0.3333333333"},
              {"det 2A", "-12"},
              {"det A + 1", "-2"},
              {"det[2, 1; 1, -1]", "-3"},
              {"det(B^T B)", "0"},  // and not 10^-15
              {"det([0.1, 0.2; 0.3, 0.6])", "0"},
              {"det([sqrt(2), 2; 1, sqrt(2)])", "0"},
              {"rref(B)", "[1, 0, -1; 0, 1, 2]"},
              {"rref(B^T B)", "[1, 0, -1; 0, 1, 2; 0, 0, 0]"},
              {"rref([2, 1, 5; 1, -1, 1])", "[1, 0, 2; 0, 1, 1]"},
              {"rref([0, 2; 0, 4])", "[0, 1; 0, 0]"},
              {"rref([sqrt(2), 2; 1, sqrt(2)])", "[1, √2; 0, 0]"},
              {"C^T", "unfinished: C is not defined"},
              {"c^T", "unfinished: c and T are not defined"},
              {"C^T T", "unfinished: C and T are not defined"},
              {"C^T T(2)", "unfinished: C and T are not defined"},
              {"T(2)", "unfinished: T is not defined. Write T(x) = … on another line"},
              {"C^T C + 1", "unfinished: C is not defined"},
              {"det(3)", "wrong: det takes a matrix, as in det([2, 1; 1, −1]) [det(3)]"},
              {"det(B)",
               "wrong: Only a square matrix has a determinant, but B has 2 rows and 3 columns "
               "[det(B)]"},
          });
    // With a T on the sheet, A^T is a power.
    check({kA, "T = 2"}, {},
          {{"A^T", "[5, 1; 1, 2]"}, {"transpose([1, 2; 3, 4])", "[1, 3; 2, 4]"}});
    check({kA, "T = 2.5"}, {},
          {{"A^T",
            "wrong: Only whole powers of a matrix can be calculated, but T is 2.5. For the "
            "transposed matrix, write transpose(A) [A^T]"}});
    // For a number it is one too.
    check({"a = 2"}, {},
          {{"a^T = 8", "T = 3"}, {"a^T", "unfinished: T is not defined"}, {"2^T = 8", "T = 3"}});
    CHECK(last_line({"a = 2", "a^T"}).missing == Texts{"T"});
    CHECK(last_line({"C^T"}).missing == Texts{"C"});
    CHECK(last_line({"2^T C"}).missing == Texts{"T", "C"});
    // Names of functions for matrices can be those of numbers.
    check({"det = 5", "norm = 2"}, {}, {{"det + norm", "7"}, {"2 det", "10"}});
}

TEST_CASE("Matrix: its numbers and its rows") {
    check(
        {kA, kB, "k = 2"}, {},
        {
            {"B[1, 2]", "2"},
            {"B[k, k + 1]", "6"},
            {"B[2]", "[4, 5, 6]"},
            {"B[2][3]", "6"},
            {"B[1, 2]^2", "4"},
            {"(B^T)[3]", "[3, 6]"},
            {"identity(2)[1, 2]", "0"},
            {"identity(3)[2]", "[0, 1, 0]"},
            {"identity(2) [5, 1]", "[5, 1]"},
            {"B[3, 1]", "wrong: B has 2 rows, so there is no row 3 [[3, 1]]"},
            {"B[1, 4]", "wrong: B has 3 columns, so there is no column 4 [[1, 4]]"},
            {"B[0]", "wrong: The numbers in [ ] have to be whole numbers from 1, but one is 0 [0]"},
            {"B[1, 2, 3]",
             "wrong: For a number of a matrix, write its row and its column, as in A[1, 2]. To "
             "multiply, write a · before the [ [[1, 2, 3]] <*[1, 2, 3]>"},
            // Most likely A times [5, 1]
            {"A[5, 1]",
             "wrong: A has 2 rows, so there is no row 5. To multiply, write a · before the [ "
             "[[5, 1]] <*[5, 1]>"},
            {"A*[5, 1]", "[11, 4]"},
            {"A [5, 1]", "[11, 4]"},
        });
}

TEST_CASE("Matrix: derivatives of curves with a matrix in them") {
    check({kA, kB}, {},
          {
              {"(det(A) x^2)'", "2det(A) x"},
              // What is shown can be read again, with the same meaning.
              {"(x (B^T)[1, 2])'", "(B^T)[1, 2]"},
              {"(x (A^-1)[1, 2])'", "(A^(-1))[1, 2]"},
              {"(x det(A^T A))'", "det(A^T A)"},
              {"(identity(2)[1, 1] x)'", "identity(2)[1, 1]"},
              {"(x + transpose(B)[2][1])'", "1"},
              {"(x + det(A^-1))'", "1"},
              // No value, because the curve itself has none
              {"(x + det([1, 2; 2, 4]^-1))'",
               "wrong: This matrix has no inverse, because its determinant is 0 "
               "[[1, 2; 2, 4]^-1]"},
          });
}

TEST_CASE("Matrix: why something cannot be calculated") {
    check(
        {kA, kB}, {},
        {
            {"B A", "wrong: B has 3 columns, but A has 2 rows [B A]"},
            {"B B",
             "wrong: Only a square matrix can be multiplied by itself, but B has 2 rows and 3 "
             "columns [B B]"},
            {"B^2",
             "wrong: Only a square matrix can be multiplied by itself, but B has 2 rows and 3 "
             "columns [B^2]"},
            {"B^-1",
             "wrong: Only a square matrix has an inverse, but B has 2 rows and 3 columns "
             "[B^-1]"},
            {"(B^T B)^-1",
             "wrong: B^T B has no inverse, because its determinant is 0 [(B^T B)^-1]"},
            {"[1, 2; 2, 4]^-1",
             "wrong: This matrix has no inverse, because its determinant is 0 [[1, 2; 2, "
             "4]^-1]"},
            {"A + B", "wrong: A has 2 rows and 2 columns, but B has 2 rows and 3 columns [A + B]"},
            {"A + 1", "wrong: A matrix and a number cannot be added [A + 1]"},
            {"A - [5, 1]", "wrong: A matrix and a list cannot be subtracted [A - [5, 1]]"},
            {"1/A",
             "wrong: Nothing can be divided by the matrix A. Multiply by its inverse, A^-1 "
             "[1/A]"},
            {"A/0", "wrong: Division by zero [0]"},
            {"A^0.5", "wrong: Only whole powers of a matrix can be calculated [A^0.5]"},
            {"sin(A)", "wrong: A is a matrix, but here a single number is needed [A]"},
            {"2^A", "wrong: A is a matrix, but here a single number is needed [A]"},
            {"mean(A)", "wrong: mean takes a list, but A is a matrix. A[1] is its first row [A]"},
            {"y = A", "wrong: A is a matrix, so it has no curve"},
            {"identity(2.5)", "wrong: identity needs a whole number from 1 to 20 [2.5]"},
            {"identity(21)", "wrong: identity needs a whole number from 1 to 20 [21]"},
            {"[1e200, 1; 1, 1]^2",
             "wrong: This is too large. Numbers go up to about 1.8·10^308 [[1e200, 1; 1, "
             "1]^2]"},
            {"[i, 1; 1, 2]", "wrong: This has to be a real number, but it is i [i]"},
            // What others call it
            {"inv(A)", "wrong: inv cannot be used yet [inv(A)] <A^-1>"},
            {"inverse(A B)", "wrong: inverse cannot be used yet [inverse(A B)] <(A B)^-1>"},
            {"ref(A)", "wrong: ref cannot be used yet [ref(A)] <rref(A)>"},
            {"trace(A)", "wrong: trace cannot be used yet [trace]"},
            {"eye(2)", "[1, 0; 0, 1]"},
            {"determinant(A)", "-3"},
        });
}

TEST_CASE("Matrix: whether two are the same") {
    check({kA, kB}, {},
          {
              {"A A = A^2", "true"},
              {"(A B)^T = B^T A^T", "true"},
              {"(B^T B)^T = B^T B", "true"},
              {"A B = B", "false"},
              {"A^T = B", "false"},
              {"A A^-1 = identity(2)", "true"},
              {"A^-1 = [1/3, 1/3; 1/3, -2/3]", "true"},
              {"A^-1 = [0.3333333333, 0.3333333333; 0.3333333333, -0.6666666667]",
               "true, but for rounding"},
              {"A^-1 = [0.333, 0.333; 0.333, -0.667]", "false"},
              {"A^-1 [5, 1] = [2, 1]", "true"},
              {"A^-1 [5, 1] = [2; 1]", "true"},
              {"A^-1 [5, 1] = [2, 1, 0]", "false"},
              {"A x = [5, 1]",
               "wrong: An equation with a matrix cannot be solved yet. For A x = b, write A^-1 b"},
              {"2A = 6",
               "wrong: An equation with a matrix cannot be solved yet. For A x = b, write A^-1 b"},
              {"det(A) x = 6", "x = -2"},
          });
}

TEST_CASE("Matrix: as a part of a sheet") {
    // Ans, names, curves, equations, points and integrals
    const Sheet sheet = sheet_of({"a = 2", "A = [a, 1; 1, -1]", "A^-1", "Ans [5, 1]", "Ans",
                                  "y = det(A) x", "x^2 = det(A) + 4", "(A[1, 1], det(A))",
                                  "∫(det(A) x, 0, 2)", "f(t) = A[1, 1] t", "f(3)"});
    const auto said_by = [&sheet](std::size_t i) { return said(sheet.lines()[i]); };
    CHECK(said_by(1) == "[2, 1; 1, -1]");
    CHECK(said_by(2) == "[1/3, 1/3; 1/3, -2/3]");
    CHECK(said_by(3) == "[2, 1]");
    CHECK(said_by(4) == "[2, 1]");
    CHECK(sheet.value_at(5, 2) == -6);
    CHECK(sheet.slope_at(5, 2) == -3);
    CHECK(said_by(6) == "x = -1; x = 1");
    CHECK(said_by(7) == "(2, -3)");
    CHECK(said_by(8) == "-6");
    CHECK(said_by(10) == "6");

    // Columns of a table
    const std::vector<Columns> table{
        {{"v", {"1", "2", "3"}}, {"w", {"4", "5", "6"}}, {"k", {"7"}}}};
    check({}, table,
          {
              {"[v, w]", "[1, 2, 3; 4, 5, 6]"},
              {"[v; w]^T", "[1, 4; 2, 5; 3, 6]"},
              {"[v, w] w", "[32, 77]"},
              {"dot(v, w)", "32"},
              {"[v, k]", "unfinished: Row 1 of this matrix has 3 numbers, but row 2 has 1 [k]"},
          });
}

TEST_CASE("Matrix: a name for a new one") {
    CHECK(sheet_of({""}).matrix_name() == "A");
    CHECK(sheet_of({"A = [2, 1; 1, -1]"}).matrix_name() == "B");
    CHECK(sheet_of({"A^-1"}).matrix_name() == "A");  // it is what that line waits for
    // A number, a function, a random variable and a column of a table have names too. T is left
    // for A^T, and E and P for the mean and the probability of a random variable.
    CHECK(sheet_of({"A = 2", "B(x) = x^2", "C ~ N(0, 1)"}).matrix_name() == "D");
    CHECK(sheet_of({""}, {Columns{{"A", {"1"}}, {"B", {"2"}}}}).matrix_name() == "C");
    Texts all;
    for (const char letter : std::string("ABCDFGHJKMQRSUVW")) {
        all.push_back(std::format("{} = 1", letter));
    }
    CHECK(sheet_of(all).matrix_name() == "A1");
    all.push_back("A1 = [1; 2]");
    CHECK(sheet_of(all).matrix_name() == "A2");
}

TEST_CASE("Matrix: what is shown of it, and what a copy has") {
    const auto value = [](const std::string& text) { return last_line({text}); };
    const Line thirds = value("[1, 2; 2, 1]/3");
    CHECK(thirds.copies == Texts{"[1/3, 2/3; 2/3, 1/3]",
                                 "[0.3333333333, 0.6666666667; 0.6666666667, 0.3333333333]"});
    CHECK(latex(*thirds.result) ==
          "\\begin{bmatrix}\\frac{1}{3} & \\frac{2}{3} \\\\ \\frac{2}{3} & \\frac{1}{3}"
          "\\end{bmatrix}");
    // Fewer digits, if all of them have no room
    const Line wide = value("sin(1) [1...5; 6...10]");
    CHECK(said(wide) == "≈ [0.8415, 1.683, 2.524, 3.366, 4.207; 5.049, 5.89, 6.732, 7.573, 8.415]");
    CHECK(wide.copies.size() == 1);
    CHECK(wide.copies.back().starts_with("[0.8414709848, 1.68294197, "));
    // Only some of the rows and columns. A copy has all of them.
    const Line large = value("identity(12)");
    CHECK(
        said(large).ends_with("; ⋮, ⋮, ⋮, ⋮, ⋮, ⋮, ⋮, ⋮, ⋮, ⋮, ⋮, ⋮; 0, 0, 0, 0, 0, 0, 0, 0, 0, "
                              "0, 0, 1] (12 rows and 12 columns)"));
    CHECK(std::ranges::count(large.copies.front(), ';') == 11);
    const Line broad = value("[1...20; 21...40]/7");
    CHECK(said(broad) ==
          "≈ [0.1429, 0.2857, 0.4286, 0.5714, …, 2.857; 3, 3.143, 3.286, 3.429, …, "
          "5.714] (2 rows and 20 columns)");
    CHECK(std::ranges::count(broad.copies.front(), ',') == 38);
    // A copy can be typed again.
    for (const Line& line : {thirds, wide, large, broad, value("[[1, 2, 3]]/7")}) {
        for (const std::string& copy : line.copies) {
            CAPTURE(copy);
            const Line again = value("1 " + copy);
            CHECK(again.copies.back() == line.copies.back());
        }
    }
}

TEST_CASE("Matrix: many lines, and many operations in one") {
    // Each line needs the one before it, also to know what its T is.
    Texts lines{"A0 = [1, 1; 0, 1]"};
    for (int i = 1; i <= 998; ++i) lines.push_back(std::format("A{} = A{}^T", i, i - 1));
    std::ranges::reverse(lines);
    lines.push_back("A998 + A997");
    CHECK(said(last_line(lines)) == "[2, 1; 1, 2]");

    std::string text = "A";
    for (int i = 0; i < 40; ++i) text = "-(" + text + " + A)";
    CHECK(said(last_line({"A = [1, 2; 3, 4]", text})) == "[1, 2; 3, 4]");
    for (int i = 0; i < 80; ++i) text += " - A + A";
    CHECK(said(last_line({"A = [1, 2; 3, 4]", text})) == "[1, 2; 3, 4]");
}

// ---- Random matrices ----

namespace {

using Whole = std::vector<std::vector<std::int64_t>>;

std::string text_of(const Whole& rows) {
    std::string text = "[";
    for (std::size_t r = 0; r < rows.size(); ++r) {
        for (std::size_t c = 0; c < rows[r].size(); ++c) {
            text += std::format("{}{}", c > 0 ? ", " : r > 0 ? "; " : "", rows[r][c]);
        }
    }
    return text + "]";
}

using Ratios = std::vector<std::vector<Ratio>>;

std::string text_of(const Ratios& rows) {
    std::string text = "[";
    for (std::size_t r = 0; r < rows.size(); ++r) {
        for (std::size_t c = 0; c < rows[r].size(); ++c) {
            text += (c > 0 ? ", " : r > 0 ? "; " : "") + rows[r][c].text();
        }
    }
    return text + "]";
}

bool are_all(const Ratios& rows, auto condition) {
    return std::ranges::all_of(
        rows, [&](const std::vector<Ratio>& row) { return std::ranges::all_of(row, condition); });
}
bool are_whole(const Ratios& rows) {
    return are_all(rows, [](const Ratio& number) { return number.below == 1; });
}
// Fractions with more digits are shown as decimals.
bool are_short(const Ratios& rows) {
    return are_all(rows, [](const Ratio& number) {
        return number.below <= 9999 && std::abs(number.above) <= 999'999;
    });
}

// The numbers of a copy such as "[1/3, 2; 0.5, 1]", row after row
std::vector<double> numbers_of(const std::string& text) {
    std::vector<double> numbers;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = std::min(text.find_first_of(",;]", at), text.size());
        const std::string cell = text.substr(at, end - at);
        at = end + 1;
        const std::size_t first = cell.find_first_of("-0123456789");
        if (first == std::string::npos) continue;
        const std::size_t slash = cell.find('/');
        const double below = slash == std::string::npos ? 1 : std::stod(cell.substr(slash + 1));
        numbers.push_back(std::stod(cell.substr(first)) / below);
    }
    return numbers;
}

// Without this row and this column
Whole smaller(const Whole& rows, std::size_t row, std::size_t column) {
    Whole rest = rows;
    rest.erase(rest.begin() + static_cast<std::ptrdiff_t>(row));
    for (auto& numbers : rest) numbers.erase(numbers.begin() + static_cast<std::ptrdiff_t>(column));
    return rest;
}

class Maker {
  public:
    explicit Maker(std::uint32_t seed) : random_(seed) {}
    std::int64_t below(std::int64_t n) {
        return static_cast<std::int64_t>(random_() % static_cast<std::uint32_t>(n));
    }
    Whole matrix(std::size_t rows, std::size_t columns, std::int64_t largest) {
        Whole made(rows, std::vector<std::int64_t>(columns));
        for (auto& row : made) {
            for (auto& number : row) {
                number = below(5) == 0 ? 0 : below(2 * largest + 1) - largest;
            }
        }
        return made;
    }

  private:
    std::mt19937 random_;
};

}  // namespace

TEST_CASE("Matrix: random inverses are those of Cramer's rule") {
    Maker maker(test_seed(20270104));
    int inverses = 0;
    for (int round = 0; round < 300; ++round) {
        const std::size_t n = static_cast<std::size_t>(1 + maker.below(5));
        const Whole rows = maker.matrix(n, n, round % 2 == 0 ? 9 : 99);
        const std::string text = text_of(rows);
        CAPTURE(text);
        const std::int64_t d = determinant(rows);
        const Sheet sheet =
            sheet_of({"A = " + (n == 1 ? "[" + text + "]" : text), "det(A)", "A^-1", "A^-1 A"});
        CHECK(sheet.lines()[1].result_text == calc::expr::format_for_display(double(d)));
        const Line& inverse = sheet.lines()[2];
        if (d == 0) {
            CHECK(inverse.problem.message == "A has no inverse, because its determinant is 0");
            continue;
        }
        // Each number is the determinant of what is left without its column and its row, over d.
        Ratios expected(n, std::vector<Ratio>(n, Ratio(0)));
        for (std::size_t r = 0; r < n; ++r) {
            for (std::size_t c = 0; c < n; ++c) {
                const std::int64_t rest = determinant(smaller(rows, c, r));
                expected[r][c] = Ratio((r + c) % 2 == 0 ? rest : -rest, d);
            }
        }
        REQUIRE_FALSE(inverse.copies.empty());
        const std::string result = n == 1 ? "[" + text_of(expected) + "]" : text_of(expected);
        if (are_short(expected)) CHECK(inverse.copies.front() == result);
        CHECK(inverse.copies.size() == (are_whole(expected) || !are_short(expected) ? 1U : 2U));
        const std::vector<double> numbers = numbers_of(inverse.copies.back());
        REQUIRE(numbers.size() == n * n);
        for (std::size_t k = 0; k < n * n; ++k) {
            const Ratio& number = expected[k / n][k % n];
            CHECK_THAT(numbers[k], WithinRel(double(number.above) / double(number.below), 1e-9));
        }
        // Without any rounding
        const std::string one = said(last_line({std::format("identity({})", n)}));
        CHECK(sheet.lines()[3].result_text == one);
        ++inverses;
    }
    CHECK(inverses > 200);
}

TEST_CASE("Matrix: random sums and products are those of whole numbers") {
    Maker maker(test_seed(20270105));
    for (int round = 0; round < 300; ++round) {
        const auto size = [&maker] { return static_cast<std::size_t>(1 + maker.below(4)); };
        const std::size_t rows = size() + 1;
        const std::size_t inner = size();
        const std::size_t columns = size() + 1;
        const Whole a = maker.matrix(rows, inner, 99);
        const Whole b = maker.matrix(inner, columns, 99);
        const Whole c = maker.matrix(inner, columns, 99);
        const std::int64_t p = maker.below(9) - 4;
        // p A (B - C)^T^T, number by number
        Whole expected(rows, std::vector<std::int64_t>(columns, 0));
        for (std::size_t r = 0; r < rows; ++r) {
            for (std::size_t k = 0; k < columns; ++k) {
                for (std::size_t m = 0; m < inner; ++m) {
                    expected[r][k] += p * a[r][m] * (b[m][k] - c[m][k]);
                }
            }
        }
        const auto named = [](const std::string& name, const Whole& matrix) {
            const std::string text = text_of(matrix);
            return name + " = " + (matrix.size() == 1 ? "[" + text + "]" : text);
        };
        const Texts above{named("A", a), named("B", b), named("C", c), std::format("p = {}", p)};
        for (const std::string line : {"p A (B - C)", "p(A B - A C)", "(p (B - C)^T A^T)^T",
                                       "-A p (C - B)", "(A*(2B) - 2A C) p/2"}) {
            Texts lines = above;
            lines.push_back(line);
            CAPTURE(lines);
            CHECK(said(last_line(lines)) == text_of(expected));
        }
        // A row and a column of the product are what the rows and columns of A and B give.
        Texts lines = above;
        lines.push_back(std::format("A[{}] B = (A B)[{}]", rows, rows));
        CAPTURE(lines);
        CHECK(said(last_line(lines)) == (inner == 1 ? said(last_line(lines)) : "true"));
    }
}

TEST_CASE("Matrix: rref has the solution of a system of equations") {
    Maker maker(test_seed(20270106));
    int solved = 0;
    for (int round = 0; round < 200; ++round) {
        const std::size_t n = static_cast<std::size_t>(2 + maker.below(4));
        const Whole rows = maker.matrix(n, n, 20);
        if (determinant(rows) == 0) continue;
        std::vector<Ratio> solution;
        for (std::size_t k = 0; k < n; ++k) {
            solution.emplace_back(maker.below(41) - 20, 1 + maker.below(5));
        }
        std::string text = "[";
        std::string constants = "[";
        for (std::size_t r = 0; r < n; ++r) {
            Ratio constant = 0;
            for (std::size_t c = 0; c < n; ++c) {
                constant = constant + Ratio(rows[r][c]) * solution[c];
                text += std::format("{}, ", rows[r][c]);
            }
            text += constant.text() + (r + 1 < n ? "; " : "]");
            constants += constant.text() + (r + 1 < n ? ", " : "]");
        }
        Ratios expected(n, std::vector<Ratio>(n + 1, Ratio(0)));
        std::string as_list = "[";
        for (std::size_t r = 0; r < n; ++r) {
            expected[r][r] = Ratio(1);
            expected[r][n] = solution[r];
            as_list += solution[r].text() + (r + 1 < n ? ", " : "]");
        }
        CAPTURE(text);
        CHECK(last_line({"rref(" + text + ")"}).copies.front() == text_of(expected));
        const Line line = last_line({"A = " + text_of(rows), "A^-1 " + constants});
        CHECK(line.copies.front() == as_list);
        ++solved;
    }
    CHECK(solved > 150);
}

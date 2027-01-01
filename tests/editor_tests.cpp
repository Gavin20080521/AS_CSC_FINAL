// Tests for typing inside a formula (docs/07-mac-app.md, section 3, step 21): how a text is seen
// (typed.hpp), and what each key does (editor.hpp).
//
// The tests write what is seen as a text. A fraction is {1/2}, an exponent ^{2}, a root √{x} or
// [3]√{8}, an integral ∫{0,1}{x dx}. □ is an empty box, • a · that nobody typed, (x⟩ a gray ), and
// ¦ the cursor. A function begins with ', a longer name with ", and − is ~ if it is a sign, as in
// −2. ↵ is a comma that begins the next row, between the equations of a system.

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/limits.hpp"
#include "calc/expr/utf8.hpp"
#include "calc/sheet/completion.hpp"
#include "calc/sheet/editor.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc/sheet/typed.hpp"
#include "calc_sheet.h"
#include "seed.hpp"

namespace {

using calc::sheet::Editor;
using calc::sheet::look_same;
using calc::sheet::Names;
using calc::sheet::Place;
using calc::sheet::read_typed;
using calc::sheet::TypedItem;
using calc::sheet::TypedKind;
using calc::sheet::TypedRow;
using calc::sheet::write_typed;

const Names& names() {
    static const Names all{
        .variables = {"a", "b", "c", "k", "n", "r", "g", "h", "t", "radius", "interest"},
        .functions = {"f"}};
    return all;
}

std::string shown(const TypedRow& row);

std::string shown(const TypedItem& item) {
    const auto part = [&](std::size_t k) {
        const std::string inside = shown(item.rows[k]);
        return inside.empty() || inside == "¦" ? inside + "□" : inside;
    };
    switch (item.kind) {
        case TypedKind::Fraction:
            return "{" + part(0) + "/" + part(1) + "}";
        case TypedKind::Power:
            return "^{" + part(0) + "}";
        case TypedKind::Root: {
            const std::string index = item.rows.size() == 2 ? part(1) : item.text;
            return (index.empty() ? "" : "[" + index + "]") + "√{" + part(0) + "}";
        }
        case TypedKind::Parentheses: {
            std::string all = "(";
            for (std::size_t k = 0; k < item.rows.size(); ++k) all += (k > 0 ? "," : "") + part(k);
            return all + (item.open ? "⟩" : ")");
        }
        case TypedKind::Brackets: {
            std::string all = "[";
            for (std::size_t k = 0; k < item.rows.size(); ++k) all += (k > 0 ? "," : "") + part(k);
            return all + (item.open ? "⟩" : "]");
        }
        case TypedKind::Matrix: {
            std::string all = "⎡";
            const std::size_t columns = std::stoul(item.text);
            for (std::size_t k = 0; k < item.rows.size(); ++k) {
                all += (k == 0 ? "" : k % columns == 0 ? ";" : ",") + part(k);
            }
            return all + (item.open ? "⟩" : "⎤");
        }
        case TypedKind::Bars:
            return "|" + part(0) + (item.open ? "⟩" : "|");
        case TypedKind::Integral:
            return "∫{" + part(0) + "," + part(1) + "}{" + part(2) +
                   (item.text.empty() ? "" : " d" + item.text) + "}";
        case TypedKind::Choice:
            return item.text + "[" + part(0) + ";" + part(1) + "]";
        case TypedKind::Caret:
            return "¦";
        case TypedKind::Lowered:
            return "₋" + item.text;
        case TypedKind::Upright:
            return (item.joined ? "" : "'") + item.text;
        case TypedKind::Word:
            return (item.joined ? "" : "\"") + item.text;
        case TypedKind::Wrong:
            return "!" + item.text;
        case TypedKind::Operator:
            return item.added ? "•" : item.text;
        case TypedKind::Sign:
            return "~" + item.text;
        case TypedKind::NextRow:
            return "↵";
        default:
            return item.text;
    }
}

std::string shown(const TypedRow& row) {
    std::string all = row.after_result ? "Ans" : "";
    for (const TypedItem& item : row.items) all += shown(item);
    return all;
}

// The line with the cursor in it.
std::string shown(const Editor& editor) {
    TypedRow line = editor.row();
    TypedRow* row = &line;
    const Place& caret = editor.caret();
    for (std::size_t i = 0; i < caret.way.size(); i += 2) {
        row = &row->items[caret.way[i]].rows[caret.way[i + 1]];
    }
    row->items.insert(row->items.begin() + static_cast<std::ptrdiff_t>(caret.at),
                      {.kind = TypedKind::Caret});
    return shown(line);
}

// Presses keys. ⌫ ⌦ ← → are these keys, ⇥ is Tab, ⇤ ⇧Tab, ⇐ and ⇒ are ← and → with ⇧, ⇱ and ⇲
// are ⌘← and ⌘→, and ⏎ stands for leaving the line. ↑ and ↓ go to the start of the row above or
// below. ⇓ selects the first number, as when the line comes from a list.
// ⟦sin(⟧ is one key of the app's keypad, for a whole name. ▦32 is a matrix with 3 rows and 2
// columns from the app's button.
void press(Editor& editor, std::string_view keys) {
    for (std::size_t i = 0; i < keys.size();) {
        const std::size_t length = calc::expr::decode_utf8(keys, i).length;
        const std::string_view key = keys.substr(i, length);
        i += length;
        if (key == "⟦") {
            const std::size_t end = keys.find("⟧", i);
            type_name(editor, keys.substr(i, end - i));
            i = end + std::string_view("⟧").size();
        } else if (key == "▦") {
            editor.put_matrix(static_cast<std::size_t>(keys[i] - '0'),
                              static_cast<std::size_t>(keys[i + 1] - '0'));
            i += 2;
        } else if (key == "⁻") {  // ⁻¹ is one key
            editor.type("⁻¹");
            i += std::string_view("¹").size();
        } else if (key == "⌫") {
            editor.erase();
        } else if (key == "⌦") {
            editor.erase_next();
        } else if (key == "←" || key == "→") {
            editor.move(key == "→");
        } else if (key == "⇐" || key == "⇒") {
            editor.move(key == "⇒", false, true);
        } else if (key == "⇥" || key == "⇤") {
            editor.move_to_box(key == "⇥");
        } else if (key == "⇱" || key == "⇲") {
            editor.move_to_end(key == "⇲");
        } else if (key == "↑" || key == "↓") {
            if (const auto row = editor.row_beside(key == "↑")) editor.put_caret(*row);
        } else if (key == "⏎") {
            editor.finish();
        } else if (key == "⇓") {
            editor.select_number(true);
        } else {
            editor.type(key);
        }
    }
}

std::vector<Place> places_of(const Editor& editor) {
    std::vector<Place> all;
    const std::size_t last = editor.number_of(editor.place(static_cast<std::size_t>(-1)));
    for (std::size_t i = 0; i <= last; ++i) all.push_back(editor.place(i));
    return all;
}

// The formulas that were used to choose the rules: as they come up in school, some of them written
// in two or three ways.
constexpr std::string_view kFormulas[] = {
    "(1/2)*x+3",
    "1/2x+3",
    "-3/4x+2",
    "1/3x^3-2x",
    "x^2-4x+3",
    "(x+1)/(x-2)",
    "1/x+2",
    "2/(x-1)+3",
    "1/(2x)",
    "3/2x",
    "(-b+sqrt(b^2-4*a*c))/(2*a)",
    "(-b+sqrt(b^2-4a*c))/2a",
    "-b/2a",
    "x^2/4+r^2/9",
    "sqrt(x)/x",
    "3sqrt(2)x",
    "sqrt(2)/2x",
    "2x^2r^3",
    "6x^2/2x",
    "(x+1)^2/4",
    "(x+1)/2x",
    "1/xr",
    "(x+r)/(x*r)",
    "1/x^2r",
    "x/r+r/x",
    "1/x-1/(x+1)",
    "1/x(x+1)",
    "(2x+1)(x-3)",
    "x(x-1)(x-2)",
    "k/2(a+h)",
    "x(x+1)(2x+1)/6",
    "a(1-r^x)/(1-r)",
    "3*2^x",
    "2^3x",
    "e^2x",
    "e^-2x",
    "100e^-0.2x",
    "5e^kx",
    "xe^-x",
    "x^2e^x",
    "e^xsin(x)",
    "e^-xcos(x)",
    "e^-0.1xsin(2x)",
    "e^2xcos(3x)",
    "1/(1+e^-x)",
    "(e^x+e^-x)/2",
    "1/sqrt(2pi)e^(-x^2/2)",
    "e^-x^2",
    "1000*1.05^x",
    "1000(1+0.05/12)^12x",
    "(1+1/x)^x",
    "ln(x)/ln(2)",
    "xln(x)-x",
    "x^2/2ln(x)-x^2/4",
    "1/xln(x)",
    "3*10^8x",
    "2sin(3x)+1",
    "1/sin(x)",
    "sin(x)^2+cos(x)^2",
    "x/2-sin(2x)/4",
    "sin(2x)/2x",
    "(1-cos(x))/x^2",
    "sin(pi/2x)",
    "3cos(2pi/5x)",
    "xsin(1/x)",
    "4/3pi*r^3",
    "pi*r^2h",
    "x/2pi",
    "1/2pi sqrt(k/x)",
    "x^2/2g",
    "x-g*x^2/2r^2",
    "a*b/(a+b)",
    "5/9(x-32)",
    "9/5x+32",
    "3/4*8x",
    "100/4/5*x",
    "2^3(4+x)",
    "(x-a)/(b/sqrt(k))",
    "e^(-(x-a)^2/2b^2)",
    "x^ar^b",
    "(1+r/k)^kx",
    "sqrt(3)/4x^2",
    "sin(30°)",
    "sin^2(x)+1",
    "sin x cos x",
    "|x-1|+|x|",
    "root(x,3)+1",
    "2e5x",
    "2^3^2",
    "√2x+1",
    "f(x+1)^2",
    "f'(x)",
    "x^radius/radius",
    "1/x^radius+1",
    "a^b^radius",
    "√radius^2",
    "1/2radius",
    "5/ln x",
    "1/sin^2 x",
    "2^cos x+1",
};

}  // namespace

TEST_CASE("Typed: a text is seen as in a textbook") {
    struct Example {
        std::string_view text;
        std::string_view seen;
    };
    const Example examples[] = {
        {"", ""},
        {"x^2+1", "x^{2}+1"},
        {"1/3+1/4", "{1/3}+{1/4}"},
        {"(x+1)/(x-2)", "{x+1/x−2}"},
        {"1/2x+3", "{1/2}x+3"},
        {"(-b+sqrt(b^2-4ac))/2a", "{~−b+√{b^{2}−4ac}/2a}"},
        {"e^2x+1", "e^{2x}+1"},
        {"x^2y", "x^{2}y"},
        {"2pi*r<=5", "2π·r≤5"},
        {"y ~ m x + b", "y∼mx+b"},
        {"int(x^2,0,1)", "∫{0,1}{x^{2} dx}"},
        {"int(t^2 dt, 0, 2)", "∫{0,2}{t^{2}dt}"},
        // Letters: names of the sheet, functions, and one letter for each name
        {"radius", "\"radius"},
        {"rad", "rad"},
        {"xsin(x)", "x'sin(x)"},
        {"v0", "v₋0"},
        {"theta", "θ"},
        // A line that goes on from the result above
        {"*2", "Ans·2"},
        {"+2", "Ans+2"},
        {"-2", "~−2"},
        // Not finished, or wrong: everything is still there to see
        {"1/", "{1/□}"},
        {"/2", "{Ans/2}"},
        {"2+", "2+"},
        {"(x+1", "(x+1⟩"},
        {"sqrt(", "√{(□⟩}"},
        {"x)", "x!)"},
        {"f(a=1=2)", "f(a!=1!=2)"},
        {"2 $ 3", "2!$3"},
        {"f(x,", "f(x,□⟩"},
        {"|x", "|x⟩"},
        {"x^", "x^{□}"},
    };
    for (const Example& example : examples) {
        INFO(example.text);
        CHECK(shown(read_typed(example.text, names())) == example.seen);
    }
}

TEST_CASE("Typed: what is seen is written as a text that says the same") {
    struct Example {
        std::string_view text;
        std::string_view written;
    };
    // The parentheses that other programs need are there, and names stay apart.
    const Example examples[] = {{"1/2x", "1/2 x"},         {"(x+1)/2a", "(x+1)/(2a)"},
                                {"e^2x", "e^(2x)"},        {"x^2y", "x^2 y"},
                                {"2^3^2", "2^(3^2)"},      {"√2x", "√(2x)"},
                                {"|x|", "abs(x)"},         {"int(x,0,1", "int(x,0,1)"},
                                {"2pi r", "2pi r"},        {"x²", "x^2"},
                                {"sin 2x", "sin 2x"},      {"y = x^2 + 1", "y = x^2 + 1"},
                                {"（1＋2）×3", "(1+2)*3"}, {"1/2 1/3", "1/2 (1/3)"},
                                {"-x^2", "-x^2"},          {"1/x(x+1)", "1/(x(x+1))"}};
    for (const Example& example : examples) {
        INFO(example.text);
        CHECK(write_typed(read_typed(example.text, names())).text == example.written);
    }
}

TEST_CASE("Typed: key by key") {
    struct Example {
        std::string_view keys;
        std::string_view seen;
        std::string_view text;
    };
    const Example examples[] = {
        // Out of a fraction, an exponent or a root
        {"1/", "{1/¦□}", "1/()"},
        {"1/3+1/4", "{1/3}+{1/4¦}", "1/3+1/4"},
        {"x^2/3", "{x^{2}/3¦}", "x^2/3"},
        {"(x+1)/(x-2)", "{x+1/x−2}¦", "(x+1)/(x-2)"},
        {"(x+1)/(x-2", "{x+1/(x−2¦⟩}", "(x+1)/((x-2))"},
        {"(-b+sqrt(b^2-4ac))/2a", "{~−b+√{b^{2}−4ac}/2a¦}", "(-b+sqrt(b^2-4ac))/(2a)"},
        {"1/2 a", "{1/2}a¦", "1/2 a"},
        {"e^2 x", "e^{2}x¦", "e^2 x"},
        {"e^2x", "e^{2x¦}", "e^(2x)"},
        {"e^2→x", "e^{2}x¦", "e^2 x"},
        {"√2x+1", "√{2x}+1¦", "√(2x)+1"},
        {"x^2=4", "x^{2}=4¦", "x^2=4"},
        {"1/2→^2", "({1/2})^{2¦}", "(1/2)^2"},
        {"(1/2)^2", "({1/2})^{2¦}", "(1/2)^2"},
        {"1/(2x)^2", "{1/(2x)^{2¦}}", "1/((2x)^2)"},
        // Letters that are behind an exponent can still become a longer name in it
        {"x^ra", "x^{r}a¦", "x^r a"},
        {"x^radius", "x^{\"radius¦}", "x^radius"},
        {"x^r^radius+1", "x^{r^{\"radius}}+1¦", "x^(r^radius)+1"},
        {"1/x^interest", "{1/x^{\"interest¦}}", "1/(x^interest)"},
        {"√radius", "√{\"radius¦}", "√radius"},
        {"x^sin(x)", "x^{'sin(x)¦}", "x^(sin(x))"},
        {"x^r adius", "x^{r}\"adius¦", "x^r adius"},  // but not if it was left
        {"x^r→adius", "x^{r}\"adius¦", "x^r adius"},
        {"x^(r)adius", "x^{r}\"adius¦", "x^r adius"},
        // A function takes what comes after its space
        {"1/sin x+1", "{1/'sinx}+1¦", "1/(sin x)+1"},
        {"1/sin^2 x", "{1/'sin^{2}x¦}", "1/(sin^2 x)"},
        {"x^ln 2", "x^{'ln2¦}", "x^(ln 2)"},
        {"1/sin x a", "{1/'sinx}a¦", "1/(sin x) a"},
        // Numbers next to each other need a ·
        {"x^2 3", "x^{2}•3¦", "x^2*3"},
        {"(1/2)3", "{1/2}•3¦", "1/2*3"},
        {"x^2 3⌫", "x^{2}¦", "x^2"},
        // The integral, with Tab, and in the order of a text
        {"int", "∫{¦□,□}{□ dx}", "int(,,)"},
        {"int0⇥1⇥x^2", "∫{0,1}{x^{2¦} dx}", "int(x^2,0,1)"},
        {"int(x^2,0,1)", "∫{0,1}{x^{2} dx}¦", "int(x^2,0,1)"},
        {"int(x^2,x,0,1)", "∫{0,1}{x^{2}dx}¦", "int(x^2 dx,0,1)"},
        {"int((x+1)^2,0,1)", "∫{0,1}{(x+1)^{2} dx}¦", "int((x+1)^2,0,1)"},
        {"int((x+1)(x-1),0,1)", "∫{0,1}{(x+1)(x−1) dx}¦", "int((x+1)(x-1),0,1)"},
        {"∫((x+1)/x,1,2)", "∫{1,2}{{x+1/x} dx}¦", "∫((x+1)/x,1,2)"},
        {"interest", "\"interest¦", "interest"},
        {"inter=", "\"inter=¦", "inter="},
        // Commas, bars, and signs of the whole line
        {"f(x,2)", "f(x,2)¦", "f(x,2)"},
        {"root(8,3)", "[3]√{8}¦", "root(8,3)"},
        {"|x+|a||", "|x+|a||¦", "abs(x+abs(a))"},
        {"f(x=x^2", "f(x)=x^{2¦}", "f(x)=x^2"},
        {"y=x^2,0<=x<=1", "y=x^{2},0≤x≤1¦", "y=x^2,0<=x<=1"},
        {"a<=b", "a≤b¦", "a<=b"},
        {"1/r~a x+b", "{1/r}∼ax+b¦", "1/r~a x+b"},
        {"inter~2", "\"inter∼2¦", "inter~2"},
        // Upper and lower part of a fraction when nothing is before the /
        {"y=/1⇥2", "y={1/2¦}", "y=1/2"},
        // Leaving the line closes what is open
        {"2(x+1⏎", "2(x+1)¦", "2(x+1)"},
        {"1/(x+1⏎", "{1/x+1}¦", "1/(x+1)"},
    };
    for (const Example& example : examples) {
        INFO(example.keys);
        Editor editor("", names());
        press(editor, example.keys);
        CHECK(shown(editor) == example.seen);
        CHECK(editor.text() == example.text);
    }
}

TEST_CASE("Typed: factorials, nCr, and random variables") {
    struct Example {
        std::string_view keys;
        std::string_view seen;
        std::string_view text;
    };
    const Example examples[] = {
        {"5!", "5!¦", "5!"},
        {"2^3!", "2^{3!¦}", "2^(3!)"},
        {"2^3→!", "(2^{3})!¦", "(2^3)!"},
        {"1/2!", "{1/2!¦}", "1/(2!)"},
        {"1/2→!", "({1/2})!¦", "(1/2)!"},
        {"sqrt5!", "√{5!¦}", "sqrt(5!)"},
        {"3!2", "3!•2¦", "3!*2"},
        {"3!x", "3!x¦", "3!x"},
        {"10 nCr 3", "C[10;3¦]", "nCr(10,3)"},
        {"10nCr3", "C[10;3¦]", "nCr(10,3)"},
        {"10C3", "C[10;3¦]", "nCr(10,3)"},
        {"1/C1→+1/C2", "{1/C₋1}+{1/C₋2¦}", "1/C1+1/C2"},  // names, for nothing is before the C
        {"3+C2/3", "3+{C₋2/3¦}", "3+C2/3"},
        {"2*P1V1/T1", "{2·P₋1V₋1/T₋1¦}", "2*P1V1/T1"},
        {"nCr(10,3)", "C[10;3]¦", "nCr(10,3)"},
        {"nCr(10,3", "C[10;3¦]", "nCr(10,3)"},
        {"10 nCr 3+1", "C[10;3]+1¦", "nCr(10,3)+1"},
        {"10 nCr 3 x", "C[10;3]x¦", "nCr(10,3) x"},
        {"2nCr(10,3)", "2C[10;3]¦", "2nCr(10,3)"},
        {"0.5^10 nCr(10,3)*2", "0.5^{10}C[10;3]·2¦", "0.5^10 nCr(10,3)*2"},
        {"10 nPr 3", "P[10;3¦]", "nPr(10,3)"},
        {"nPr(10,3)x", "P[10;3]x¦", "nPr(10,3)x"},
        {"1/10 nCr 3+x", "{1/C[10;3]}+x¦", "1/(nCr(10,3))+x"},
        {"10 nCr 3^2", "C[10;3^{2¦}]", "nCr(10,3^2)"},
        {"10 nCr 3→^2", "C[10;3]^{2¦}", "nCr(10,3)^2"},
        {"10 nCr 3⌫", "C[10;¦□]", "nCr(10,)"},
        {"10 nCr 3⌫⌫", "10¦", "10"},
        {"10 nCr →x", "C[10;□]x¦", "nCr(10,) x"},
        {"10 nPrice", "10\"nPrice¦", "10 nPrice"},
        {"nCk", "C[n;k¦]", "nCr(n,k)"},
        {"nCr", "C[n;r¦]", "nCr(n,r)"},
        // A C is a letter where nothing is before it to choose from, as in Q = CV.
        {"Q=Ck", "Q=Ck¦", "Q=Ck"},
        {"1-Ck", "1−Ck¦", "1-Ck"},
        {"y=/Ck", "y={Ck¦/□}", "y=Ck/()"},
        // In a line that is wrong anyway, nCr takes only what is behind the last sign.
        {"x*x*x*x/2→*!nCr", "{x·x·x·x/2}·C[!;¦□]", "x*x*x*x/2*nCr(!,)"},
        {"P(X<a=0.95", "P(X<a)=0.95¦", "P(X<a)=0.95"},
        {"P(X=3=0.25", "P(X=3)=0.25¦", "P(X=3)=0.25"},
        {"P(85<X<115", "P(85<X<115¦⟩", "P(85<X<115)"},
        {"P(X<=3)+1", "P(X≤3)+1¦", "P(X<=3)+1"},
        {"P(|X|<2", "P(|X|<2¦⟩", "P(abs(X)<2)"},
        {"1-P(X=0", "1−P(X=0¦⟩", "1-P(X=0)"},
        {"E(X", "E(X¦⟩", "E(X)"},
        {"Var(X", "'Var(X¦⟩", "Var(X)"},
        {"X~N(0,1)⇓100⇥15", "X∼N(100,15¦)", "X~N(100,15)"},
        {"P(-1<X<1)⇓85⇥115", "P(85<X<115¦)", "P(85<X<115)"},
        {"P(X<5)=0.1,P(X>9)=0.3⇓⇥8", "P(X<5)=0.1,P(X>8¦)=0.3", "P(X<5)=0.1,P(X>8)=0.3"},
        {"X~chi^2(3)", "X∼χ²(3)¦", "X~chi2(3)"},
        {"X~χ²(3)", "X∼χ²(3)¦", "X~chi2(3)"},
        {"X~B(10,1/4)", "X∼B(10,{1/4})¦", "X~B(10,1/4)"},
        {"P(x=x^2", "P(x)=x^{2¦}", "P(x)=x^2"},
        {"P(t=100", "P(t)=100¦", "P(t)=100"},
        {"normalcdf(-1E99,115,100,15", "'normalcdf(~−1e99,115,100,15¦⟩",
         "normalcdf(-1e99,115,100,15)"},
    };
    const Names known{.variables = {"n", "r", "k", "p"}, .functions = {"f"}, .randoms = {"X"}};
    for (const Example& example : examples) {
        INFO(example.keys);
        Editor editor("", known);
        press(editor, example.keys);
        CHECK(shown(editor) == example.seen);
        CHECK(editor.text() == example.text);
    }
}

TEST_CASE("Typed: lists, and their functions") {
    struct Example {
        std::string_view keys;
        std::string_view seen;
        std::string_view text;
    };
    const Example examples[] = {
        {"[", "[¦□⟩", "[]"},
        {"[3,5,8]", "[3,5,8]¦", "[3,5,8]"},
        {"L=[3,5", "L=[3,5¦⟩", "L=[3,5]"},
        {"[3,5]⌫", "[3,5¦⟩", "[3,5]"},
        {"[3,5⏎", "[3,5]¦", "[3,5]"},
        {"{3,5}", "[3,5]¦", "[3,5]"},
        {"[3,5)", "[3,5]¦", "[3,5]"},
        {"(3,5]", "(3,5)¦", "(3,5)"},
        {"[1/2,1/3]", "[{1/2},{1/3}]¦", "[1/2,1/3]"},
        {"[3,5]/2+1", "{[3,5]/2}+1¦", "[3,5]/2+1"},
        {"2[3,5]", "2[3,5]¦", "2[3,5]"},
        {"x^[1,2]+1", "x^{[1,2]}+1¦", "x^([1,2])+1"},
        {"3]", "3!]¦", "3]"},
        // ... is one sign, from its second dot on
        {"[1...10]", "[1…10]¦", "[1...10]"},
        {"[1,..,10]", "[1,…,10]¦", "[1,...,10]"},
        {"[1,3,…,9]", "[1,3,…,9]¦", "[1,3,...,9]"},
        {"[1....9]", "[1…9]¦", "[1...9]"},
        {"[1.5,.5]", "[1.5,.5]¦", "[1.5,.5]"},
        {"[1...⌫", "[1¦⟩", "[1]"},
        // One number of a list
        {"L[2]", "L[2]¦", "L[2]"},
        {"L[2]^2", "L[2]^{2¦}", "L[2]^2"},
        {"1/L[2]+1", "{1/L[2]}+1¦", "1/(L[2])+1"},
        {"L[2]!", "L[2]!¦", "L[2]!"},
        // Functions of lists, also as others write them
        {"mean([3,5", "'mean([3,5¦⟩⟩", "mean([3,5])"},
        {"sum((L-mean(L))^2)", "'sum((L−'mean(L))^{2})¦", "sum((L-mean(L))^2)"},
        {"2max(L)", "2'max(L)¦", "2max(L)"},
        {"Sum(L)", "'sum(L)¦", "sum(L)"},
        {"avg(L)", "'mean(L)¦", "mean(L)"},
        {"average(L)", "'mean(L)¦", "mean(L)"},
        {"dim(L)", "'count(L)¦", "count(L)"},
        {"hist(L)", "'histogram(L)¦", "histogram(L)"},
        // Each letter of a longer name stays, although dim, hist and max are such functions.
        {"histogram(L", "'histogram(L¦⟩", "histogram(L)"},
        {"dimension=2", "\"dimension=2¦", "dimension=2"},
        {"history", "\"history¦", "history"},
        {"Summer", "\"Summer¦", "Summer"},
        {"maximum", "\"maximum¦", "maximum"},
        // A button adds histogram(v, 5), and the first thing to change is the 5.
        {"histogram(L,5)⇓2", "'histogram(L,2¦)", "histogram(L,2)"},
        {"histogram(L,L,0.5)⇓2", "'histogram(L,L,2¦)", "histogram(L,L,2)"},
    };
    const Names known{.variables = {"L", "x"}};
    for (const Example& example : examples) {
        INFO(example.keys);
        Editor editor("", known);
        press(editor, example.keys);
        CHECK(shown(editor) == example.seen);
        CHECK(editor.text() == example.text);
    }
    // There is no width to change.
    for (const std::string_view line :
         {"histogram(L)", "histogram(L,a)", "boxplot(L)", "max(L,5)"}) {
        INFO(line);
        Editor editor(line, known);
        CHECK_FALSE(editor.select_number(true));
        CHECK_FALSE(editor.select_number(false));
    }
    Editor own("histogram(2,5)", Names{.functions = {"histogram"}});
    CHECK_FALSE(own.select_number(false));
}

TEST_CASE("Typed: matrices") {
    struct Example {
        std::string_view keys;
        std::string_view seen;
        std::string_view text;
    };
    const Example examples[] = {
        // A ; makes one of a list, and a comma behind the last column adds a column.
        {"[2,1", "[2,1¦⟩", "[2,1]"},
        {"[2,1;", "⎡2,1;¦□,□⟩", "[2,1;,]"},
        {"[2,1;1", "⎡2,1;1¦,□⟩", "[2,1;1,]"},
        {"[2,1;1,-1", "⎡2,1;1,~−1¦⟩", "[2,1;1,-1]"},
        {"[2,1;1,-1]", "⎡2,1;1,~−1⎤¦", "[2,1;1,-1]"},
        {"[2,1;1,-1)", "⎡2,1;1,~−1⎤¦", "[2,1;1,-1]"},
        {"{2,1；1,-1}", "⎡2,1;1,~−1⎤¦", "[2,1;1,-1]"},
        {"A=[2,1;1,-1⏎", "A=⎡2,1;1,~−1⎤¦", "A=[2,1;1,-1]"},
        {"[2;1;5]", "⎡2;1;5⎤¦", "[2;1;5]"},
        {"[2;1,5", "⎡2,□;1,5¦⟩", "[2,;1,5]"},
        {"[2,1;1,-1,3", "⎡2,1,□;1,~−1,3¦⟩", "[2,1,;1,-1,3]"},
        {"[2,1;1,-1;3", "⎡2,1;1,~−1;3¦,□⟩", "[2,1;1,-1;3,]"},
        {"[1/2,x^2;√3,1]", "⎡{1/2},x^{2};√{3},1⎤¦", "[1/2,x^2;√3,1]"},
        {"[1/2;3]", "⎡{1/2};3⎤¦", "[1/2;3]"},
        {"[f(2;3)", "[f(2,3)¦⟩", "[f(2,3)]"},
        {"2;3", "2,3¦", "2,3"},
        // As a TI-84 and others write it. It is a matrix once the last ] is there.
        {"[[2,1][1,-1", "[[2,1][1,~−1¦⟩⟩", "[[2,1][1,-1]]"},
        {"[[2,1][1,-1]]", "⎡2,1;1,~−1⎤¦", "[2,1;1,-1]"},
        {"[[2,1],[1,-1]]", "⎡2,1;1,~−1⎤¦", "[2,1;1,-1]"},
        {"[[2,1];", "⎡2,1;¦□,□⟩", "[2,1;,]"},
        {"[[2,1];[1,-1]", "⎡2,1;1,~−1¦⟩", "[2,1;1,-1]"},
        {"[[2,1][1,-1⏎", "⎡2,1;1,~−1⎤¦", "[2,1;1,-1]"},
        {"[[2,1]]", "⎡2,1⎤¦", "[[2,1]]"},
        {"[[2,1]]^T", "⎡2,1⎤^{T¦}", "[[2,1]]^T"},
        // Products, and a number of a matrix
        {"A[1,2]", "A[1,2]¦", "A[1,2]"},
        {"A [1,2]", "A[1,2]¦", "A [1,2]"},
        {"(A) [1,2]", "(A)[1,2]¦", "(A) [1,2]"},
        {"2 [1,2]", "2[1,2]¦", "2[1,2]"},
        {"A[1;2]", "A⎡1;2⎤¦", "A[1;2]"},
        {"A^-1[5,1]", "A^{~−1}[5,1]¦", "A^-1 [5,1]"},
        {"A^-1 A", "A^{~−1}A¦", "A^-1 A"},
        {"[2;1]/2+1", "{⎡2;1⎤/2}+1¦", "[2;1]/2+1"},
        {"[2;1]^2", "⎡2;1⎤^{2¦}", "[2;1]^2"},
        // The transposed one: the T is all of the exponent, if nothing says what T is.
        {"A^TA", "A^{T}A¦", "A^T A"},
        {"A^T+1", "A^{T}+1¦", "A^T+1"},
        {"AᵀA", "A^{T}A¦", "A^T A"},
        {"(AB)ᵀC", "(AB)^{T}C¦", "(AB)^T C"},
        {"A⁻¹A", "A^{~−1}A¦", "A^-1 A"},
        {"A⟦⁻¹⟧A", "A^{~−1}A¦", "A^-1 A"},
        {"Aᵀ⁻¹", "(A^{T})^{~−1}¦", "(A^T)^-1"},
        {"det A", "'detA¦", "det A"},
        // Tab, also to an empty box, and from the last one out of the matrix
        {"A=▦22", "A=⎡¦□,□;□,□⎤", "A=[,;,]"},
        {"A=▦222⇥1⇥1⇥-1", "A=⎡2,1;1,~−1¦⎤", "A=[2,1;1,-1]"},
        {"A=▦222⇥1⇥1⇥-1⇥", "A=⎡2,1;1,~−1⎤¦", "A=[2,1;1,-1]"},
        {"A=▦222,1;1,-1]", "A=⎡2,1;1,~−1⎤¦", "A=[2,1;1,-1]"},
        {"▦222→1→1→-1→", "⎡2,1;1,~−1⎤¦", "[2,1;1,-1]"},
        {"▦221/2⇥3", "⎡{1/2},3¦;□,□⎤", "[1/2,3;,]"},
        {"▦22/1⇥2⇥3", "⎡{1/2},3¦;□,□⎤", "[1/2,3;,]"},
        {"[2,1;1,3]⇤⇤4", "⎡2,1;4¦,3⎤", "[2,1;4,3]"},
        {"▦22⇤", "¦⎡□,□;□,□⎤", "[,;,]"},
        {"int0⇥▦215⇥6⇥", "∫{0,⎡5;6⎤}{¦□ dx}", "int(,0,[5;6])"},
        {"[2;1]x[3;4]⇤⇤⇤⇤5", "⎡2;5¦⎤x⎡3;4⎤", "[2;5]x[3;4]"},
        {"[2;1]x[3;4]⇱⇥⇥⇥⇥5", "⎡2;1⎤x⎡5¦;4⎤", "[2;1]x[5;4]"},
        // ↑ and ↓, which go to the start of the box above or below
        {"[2,1;1,-1↑", "⎡2,¦1;1,~−1⟩", "[2,1;1,-1]"},
        {"[2,1;1,-1↑↓", "⎡2,1;1,¦~−1⟩", "[2,1;1,-1]"},
        {"[2,1;1/3↑", "⎡2,1;{¦1/3},□⟩", "[2,1;1/3,]"},
        {"[2,1;1/3↑↑", "⎡¦2,1;{1/3},□⟩", "[2,1;1/3,]"},
        // ⌫ takes an empty row or column away, and otherwise goes to the box before.
        {"[2,1;⌫", "[2,1¦⟩", "[2,1]"},
        {"[2,1;1,⌫", "⎡2,1;1¦,□⟩", "[2,1;1,]"},
        {"[2,1;1,⌫⌫⌫", "[2,1¦⟩", "[2,1]"},
        {"[2,1;1,-1,⌫", "⎡2,1;1,~−1¦⟩", "[2,1;1,-1]"},
        {"[2,1;1,-1]⌫", "⎡2,1;1,~−1¦⟩", "[2,1;1,-1]"},
        {"[[2,1]]⌫⌫", "⎡2,¦□⎤", "[[2,]]"},
        {"▦22⌫", "¦", ""},
        {"▦232→→→→⌫", "⎡2,□,¦□⎤", "[[2,,]]"},
        {"▦22→→3⌫⌫", "¦", ""},
        {"▦22→→3←⌫", "⎡□,¦□;3,□⎤", "[,;3,]"},
        {"▦22→→3←⌫⌫", "⎡¦3,□⎤", "[[3,]]"},
        {"[1,2,3;4,5,6]⇤⇤⇤⇤⌫⌫⌫", "⎡1,¦□,□;4,5,6⎤", "[1,,;4,5,6]"},
        {"a▦222←⌫", "a¦⎡2,□;□,□⎤", "a[2,;,]"},
        // ⌦ does the same with what is behind the cursor.
        {"[2,1;1,3]⇱⌦", "⎡¦□,1;1,3⎤", "[,1;1,3]"},
        {"[2,1;1,3]⇱⌦⌦", "⎡□,¦1;1,3⎤", "[,1;1,3]"},
        {"[2,1;1,3]⇱⌦⌦⌦⌦", "⎡¦1,3⎤", "[[1,3]]"},
        {"[2,1;1,3]⇱⌦⌦⌦⌦⌦⌦⌦⌦", "¦", ""},
        {"[1,2,3;4,5,6]⇱→→→⌦→→→→→⌦⌦", "⎡1,3;4,¦6⎤", "[1,3;4,6]"},
        {"[1,2,3;4,5,6]⇱→→→⌦→→→→→⌦←⌦", "⎡1,3;4¦,6⎤", "[1,3;4,6]"},
        {"[2,1;,]⇱→→→→⌦", "⎡2,1¦⎤", "[[2,1]]"},
        // The button gives the matrix that the cursor is in another size.
        {"[2,1;1,3]←▦33", "⎡2,1,¦□;1,3,□;□,□,□⎤", "[2,1,;1,3,;,,]"},
        {"[2,1;1,3]←▦12", "⎡2,1¦⎤", "[[2,1]]"},
        {"[2,1;1,3]←▦11", "⎡2¦⎤", "[[2]]"},
        {"▦22▦32", "⎡¦□,□;□,□;□,□⎤", "[,;,;,]"},
        {"A▦12", "A⎡¦□,□⎤", "A [[,]]"},
        {"x+1⇐⇐⇐▦12", "⎡¦□,□⎤", "[[,]]"},
        // What is selected is typed over, and a comma takes what is behind the cursor along.
        {"[2,1;1,3]⇱→⇥⇤5", "⎡5¦,1;1,3⎤", "[5,1;1,3]"},
        {"[2,1;1,35←,", "⎡2,1,□;1,3,¦5⟩", "[2,1,;1,3,5]"},
        {"[2,1;1,35←;", "⎡2,1;1,3;¦5,□⟩", "[2,1;1,3;5,]"},
        {"[2,1,3,4←←←;", "⎡2,1;¦3,4⟩", "[2,1;3,4]"},
    };
    const Names known{.variables = {"A", "a"}};
    for (const Example& example : examples) {
        INFO(example.keys);
        Editor editor("", known);
        press(editor, example.keys);
        CHECK(shown(editor) == example.seen);
        CHECK(editor.text() == example.text);
    }

    // With a T on the sheet, (A)^TA is A^(T A), as it is with any other name.
    Editor power("", Names{.variables = {"A", "T"}});
    press(power, "(A)^TA");
    CHECK(shown(power) == "(A)^{TA¦}");

    // A text that is not typed
    struct Text {
        std::string_view text;
        std::string_view seen;
    };
    const Text texts[] = {
        {"[2, 1; 1, -1]", "⎡2,1;1,~−1⎤"},
        {"[[2, 1] [1, -1]]", "⎡2,1;1,~−1⎤"},
        {"[1, 2; 3]", "⎡1,2;3,□⎤"},
        {"[1...3; 4, ..., 6]", "⎡1…3,□,□;4,…,6⎤"},
        {"[u; v]^T", "⎡u;v⎤^{T}"},
        {"L[[1, 2]]", "L[[1,2]]"},
        {"L[[1, 2], [3, 4]]", "L⎡1,2;3,4⎤"},
        {"[[1, 2], 3]", "[[1,2],3]"},
        {"[[1, 2; 3, 4]]", "[⎡1,2;3,4⎤]"},
        {"[[1, 2], ]", "[[1,2],□]"},
        {"|[1; 2]|", "|⎡1;2⎤|"},
        {"[1/; 2^]", "⎡{1/□};2^{□}⎤"},
        {"(1; 2", "(1,2⟩"},
        {"[|1; 2|]", "[|1!;2|]"},
        {"[(1]; 2", "[(1⟩]!;2"},
    };
    for (const Text& example : texts) {
        INFO(example.text);
        const Names other{.variables = {"L", "u", "v"}};
        CHECK(shown(read_typed(example.text, other)) == example.seen);
        Editor editor(example.text, other);
        CHECK(editor.text() == example.text);
        CHECK(shown(editor.row()) == example.seen);
    }

    // So many empty boxes do not fit in a line.
    std::string jagged = "[";
    for (int i = 0; i < 100; ++i) jagged += "1,";
    for (int i = 0; i < 100; ++i) jagged += "1;";
    const TypedRow flat = read_typed(jagged + "1]", known);
    REQUIRE(flat.items.size() == 1);
    CHECK(flat.items[0].kind == TypedKind::Brackets);
    CHECK(write_typed(flat).text == jagged + "1]");
    Editor large("", known);
    CHECK(large.put_matrix(20, 20));
    CHECK(large.matrix_size() == std::pair(20UZ, 20UZ));
    CHECK_FALSE(large.put_matrix(40, 30));
    CHECK(large.matrix_size() == std::pair(20UZ, 20UZ));
    large.move_to_end(true);
    CHECK(large.matrix_size() == std::pair(0UZ, 0UZ));

    // Where a new matrix goes into the line itself, and not on the next one.
    for (const auto& [keys, expected] : {std::pair{"", false},
                                         {"A=", true},
                                         {"2A+", true},
                                         {"2A+⇱", false},
                                         {"A=-", true},
                                         {"A", false},
                                         {"2", false},
                                         {"A!", false},
                                         {"det(", true},
                                         {"det(A", false},
                                         {"det(A)", false},
                                         {"sin ", true},
                                         {"dot(A,", true},
                                         {"1/", true},
                                         {"A^", true},
                                         {"2A⇐", true},  // the A is typed over
                                         {"[2,1;1,3]", false}}) {
        INFO(keys);
        Editor editor("", known);
        press(editor, keys);
        CHECK(editor.expects_value() == expected);
    }
}

TEST_CASE("Typed: ⌫, ⌦ and the arrows") {
    struct Example {
        std::string_view start;
        std::string_view keys;
        std::string_view seen;
    };
    const Example examples[] = {
        {"x+12", "⌫", "x+1¦"},
        {"2pi", "⌫", "2¦"},
        {"1/23", "⌫", "{1/2¦}"},  // the last sign inside of the fraction
        {"1/2", "⌫", "{1/¦□}"},   // then the bar
        {"1/2", "⌫⌫", "1¦"},
        {"(x+1)/2", "⌫⌫", "(x+1)¦"},
        {"x^2", "⌫⌫", "x¦"},
        {"(x+1)", "⌫", "(x+1¦⟩"},  // a black ) is gray again
        {"sqrt(x)", "⌫⌫", "¦"},
        {"int(x,0,1)", "⌫⌫⌫", "∫{0,¦□}{□ dx}"},
        {"int(x,0,1)", "⌫⌫⌫⌫⌫⌫", "¦"},
        {"1/2x", "←", "{1/2}¦x"},
        {"1/2x", "←←", "{1/2¦}x"},
        {"1/2x", "←←x", "{1/2x¦}x"},  // a letter goes where the cursor is
        {"1/2x", "←←x→+", "{1/2x}+¦x"},
        {"1/2x", "←←←←←", "{¦1/2}x"},
        {"x^2+1", "←←←", "x^{2¦}+1"},
        {"x^2+1", "←←←←←", "x¦^{2}+1"},
        {"x+1", "⌦", "x+1¦"},
        {"x+1", "←←⌦", "x¦•1"},
        {"x+1", "←←⌦⌦⌦", "x¦"},
        {"f(x,2)", "←←←⌦", "f(x¦•2)"},
        {"int(x,1,2)", "←←←←⌦⌦", "∫{1,□}{¦□ dx}"},
        {"1/2", "←←←⌦", "1¦2"},  // out of the numerator, on into the denominator
        {"a x", "←⌫", "¦x"},
        {"a*tan(x)", "←←←←←←⌫", "a¦'tan(x)"},  // not atan
        {"int(x,0,1)", "⇤⇤⇤", "∫{0,1}{x dx}¦"},
        {"int(,,)", "←←", "∫{□,¦□}{□ dx}"},
    };
    for (const Example& example : examples) {
        INFO(example.start << " " << example.keys);
        Editor editor(example.start, names());
        press(editor, example.keys);
        CHECK(shown(editor) == example.seen);
    }

    Editor fraction("(x+1)/(2x)");
    press(fraction, "←");
    REQUIRE(fraction.row_beside(true).has_value());
    CHECK_FALSE(fraction.row_beside(false).has_value());
    fraction.put_caret({.way = fraction.row_beside(true)->way, .at = 1});
    CHECK(shown(fraction) == "{x¦+1/2x}");
    CHECK(fraction.row_beside(false).has_value());

    // At the ends of the line there is nothing to do: the app joins lines or goes to the next one.
    Editor line("x");
    CHECK_FALSE(line.erase_next());
    CHECK_FALSE(line.move(true));
    CHECK_FALSE(line.move_to_box(true));
    line.move_to_end(false);
    CHECK_FALSE(line.erase());
    CHECK_FALSE(line.move(false));
    CHECK(line.text() == "x");
}

// What Undo goes back to, step by step, after keys were pressed in an empty line. Like the app, it
// keeps what was there before each change of the text.
static std::string undone(std::string_view keys) {
    struct Change {
        std::string before;
        std::size_t same_step;
    };
    std::vector<Change> changes;
    Editor editor("", names());
    for (std::size_t i = 0; i < keys.size();) {
        const std::size_t length = calc::expr::decode_utf8(keys, i).length;
        const std::string text = editor.text();
        const std::string before = shown(editor);
        press(editor, keys.substr(i, length));
        i += length;
        if (editor.text() != text) changes.push_back({before, editor.same_step()});
    }
    std::string all;
    while (!changes.empty()) {
        REQUIRE(changes.back().same_step < changes.size());
        changes.resize(changes.size() - changes.back().same_step);
        all += changes.back().before + (changes.size() > 1 ? "  " : "");
        changes.pop_back();
    }
    return all;
}

TEST_CASE("Typed: a number, a name and any other sign are one step to undo") {
    struct Example {
        std::string_view keys;
        std::string_view undone;
    };
    const Example examples[] = {
        {"12.5+radius", "12.5+¦  12.5¦  ¦"},
        {"1/2+3", "{1/2}+¦  {1/2¦}  {1/¦□}  1¦  ¦"},
        {"sin(pi/6)", "'sin({π/¦□}⟩  'sin(π¦⟩  'sin(¦□⟩  'sin¦  ¦"},
        {"int0⇥1⇥x", "∫{0,1}{¦□ dx}  ∫{0,¦□}{□ dx}  ∫{¦□,□}{□ dx}  ¦"},
        {"0<=x>=2", "0≤x≥¦  0≤x¦  0≤¦  0¦  ¦"},
        {"-.5theta", "~−.5¦  ~−¦  ¦"},
        {"2e-3x", "2e−3¦  ¦"},
        {"v0=v_max", "v₋0=¦  v₋0¦  ¦"},
        // Which letters are one name is only known at the last one.
        {"exp(x)", "'exp(¦□⟩  'exp¦  ¦"},
        {"xsin2x", "x'sin2¦  x'sin¦  x¦  ¦"},
        {"asqrt2", "a√{¦□}  a¦  ¦"},
        {"ax", "a¦  ¦"},    // a times x
        {"interest", "¦"},  // int was an integral
        // A space, an arrow and so on: something else begins.
        {"a b", "a¦  ¦"},
        {"x^2 3", "x^{2}¦  x^{¦□}  x¦  ¦"},
        {"12←3", "1¦2  ¦"},
        {"12←→3", "12¦  ¦"},
        {"12⇐3", "1¦2  ¦"},
        // Deleting
        {"12+radius⌫⌫⌫⌫⌫⌫⌫⌫", "12¦  12+¦  12+\"radius¦  12+¦  12¦  ¦"},
        {"radius⌫⌫⌫", "\"radius¦  ¦"},
        {"1/pi⌫⌫⌫", "1¦  {1/¦□}  {1/π¦}  {1/¦□}  1¦  ¦"},
        {"2e-3⌫⌫⌫⌫", "2e−3¦  ¦"},
        {"int⌫⌫⌫", "∫{¦□,□}{□ dx}  ¦"},
        {"12⌫3⌫", "13¦  1¦  12¦  ¦"},
        {"12⌫←→⌫", "1¦  12¦  ¦"},
        {"12a+3←←←←←⌦⌦⌦", "¦a+3  ¦12a+3  12a+¦  12a¦  12¦  ¦"},
        {"123←⌫⌦", "1¦3  12¦3  ¦"},  // in two directions
    };
    for (const Example& example : examples) {
        INFO(example.keys);
        CHECK(undone(example.keys) == example.undone);
    }
    for (const std::string_view name :
         {"radius", "interest", "sqrt",    "cbrt",  "int", "asin", "acos", "atan",
          "sin",    "cos",      "tan",     "exp",   "ln",  "log",  "abs",  "root",
          "Ans",    "pi",       "epsilon", "theta", "rho", "x1"}) {
        INFO(name);
        CHECK(undone("2+" + std::string(name)) == "2+¦  2¦  ¦");
    }
}

TEST_CASE("Typed: with something selected") {
    struct Example {
        std::string_view start;
        std::string_view keys;
        std::string_view seen;
    };
    const Example examples[] = {
        {"x+1", "⇐⇐⇐(", "(x+1)¦"},      {"x+1", "⇐⇐⇐/2", "{x+1/2¦}"},
        {"x+1", "⇐⇐⇐^2", "(x+1)^{2¦}"}, {"2+x", "⇐^2", "2+x^{2¦}"},
        {"x+1", "⇐⇐⇐√", "√{x+1}¦"},     {"x+1", "⇐⇐⇐|", "|x+1|¦"},
        {"x+1", "⇐⌫", "x+¦"},           {"x+1", "⇐2", "x+2¦"},
        {"1+1/2", "⇐⇐⌫", "1¦"},  // a whole fraction
        {"x+1", "⇐⇐←", "x¦+1"},  // an arrow goes to that end of what is selected
    };
    for (const Example& example : examples) {
        INFO(example.start << " " << example.keys);
        Editor editor(example.start, names());
        press(editor, example.keys);
        CHECK(shown(editor) == example.seen);
    }

    Editor editor("y=(x+1)/(x-2)+3", names());
    CHECK(editor.copy().empty());
    editor.select_all();
    CHECK(editor.copy() == "y=(x+1)/(x-2)+3");
    editor.select({.at = 2}, {.at = 3});
    CHECK(editor.copy() == "(x+1)/(x-2)");
    editor.put_caret({.at = 5});
    editor.paste("(x+1)/2");
    CHECK(shown(editor) == "y={x+1/x−2}+3•{x+1/2}¦");

    // A double click takes a name or a number.
    Editor words("2radius+125", names());
    words.select_word({.at = 4});
    CHECK(words.copy() == "radius");
    words.select_word({.at = 9});
    CHECK(words.copy() == "125");
}

TEST_CASE("Typed: names that have a key of their own") {
    struct Example {
        std::string_view keys;
        std::string_view seen;
        std::string_view text;
    };
    const Example examples[] = {
        // The same letters one by one would be asin(x), 2e-3 and the name of another variable.
        {"a⟦sin(⟧x)", "a'sin(x)¦", "a sin(x)"},
        {"asin(x)", "'asin(x)¦", "asin(x)"},
        {"2⟦e⟧-3", "2e−3¦", "2 e-3"},
        {"2⟦e⟧^x", "2e^{x¦}", "2e^x"},
        {"ra⟦x⟧", "rax¦", "ra x"},
        {"a⟦x⟧²+b⟦x⟧+c", "ax^{2}+bx+c¦", "a x^2+b x+c"},
        {"radius⟦π⟧", "\"radiusπ¦", "radius π"},
        {"⟦x⟧⟦y⟧", "xy¦", "x y"},
        {"v0⟦x⟧", "v₋0x¦", "v0 x"},
        // What comes behind goes on with it, as with any letter.
        {"⟦x⟧1", "x₋1¦", "x1"},
        {"⟦x⟧'", "x′¦", "x'"},
        // Fractions, exponents and roots go as far as if they were typed letter by letter.
        {"1/⟦x⟧⟦sin(⟧x)+1", "{1/x'sin(x)}+1¦", "1/(x sin(x))+1"},
        {"1/a⟦sin(⟧x)", "{1/a'sin(x)¦}", "1/(a sin(x))"},
        {"⟦e⟧^2⟦x⟧", "e^{2x¦}", "e^(2x)"},
        {"⟦e⟧^-⟦x⟧⟦sin(⟧x", "e^{~−x}'sin(x¦⟩", "e^(-x)sin(x)"},
        {"⟦e⟧^a⟦sin(⟧x", "e^{a}'sin(x¦⟩", "e^a sin(x)"},
        {"√⟦x⟧+1", "√{x}+1¦", "√x+1"},
        {"⟦sin(⟧⟦π⟧/6", "'sin({π/6¦}⟩", "sin(π/6)"},
        // What is behind the cursor stays there.
        {"x+1←←⟦sin(⟧x", "x'sin(x¦)+1", "x sin(x)+1"},
        {"radius←←←←←←⟦x⟧", "x¦\"radius", "x radius"},
        {"rat←←←⟦x⟧", "x¦rat", "x rat"},
        {"speed←←←←←⟦x⟧", "x¦\"speed", "x speed"},
        {"+1←←⟦root(⟧3⇥8", "[3]√{8¦}+1", "root(8,3)+1"},
        {"+1←←⟦nCr(⟧8⇥3", "C[8;3¦]+1", "nCr(8,3)+1"},
        // Functions with boxes, and nCr between two numbers
        {"a⟦root(⟧3⇥8→+1", "a[3]√{8}+1¦", "a root(8,3)+1"},
        {"a⟦∫⟧0⇥1⇥x", "a∫{0,1}{x¦ dx}", "a∫(x,0,1)"},
        {"⟦nCr(⟧10⇥3", "C[10;3¦]", "nCr(10,3)"},
        {"10⟦nCr(⟧3+1", "C[10;3]+1¦", "nCr(10,3)+1"},
        {"2(k+1)⟦nCr(⟧3", "2C[k+1;3¦]", "2nCr(k+1,3)"},
        {"a⟦abs(⟧x", "a|x¦⟩", "a abs(x)"},
        // Those of lists: max can also be the end of a name.
        {"x⟦max(⟧2,3)+1", "x'max(2,3)+1¦", "x max(2,3)+1"},
        {"a⟦mean(⟧[3,5", "a'mean([3,5¦⟩⟩", "a mean([3,5])"},
        // The imaginary unit
        {"a⟦i⟧", "ai¦", "a i"},
        {"2⟦i⟧+1", "2i+1¦", "2i+1"},
        {"⟦e⟧^⟦i⟧⟦π⟧", "e^{iπ¦}", "e^(i π)"},
        {"a⟦conj(⟧3+4⟦i⟧", "a'conj(3+4i¦⟩", "a conj(3+4i)"},
        // Deleting what is between two names does not join them either.
        {"a+⟦sin(⟧x)←←←←←←⌫", "a¦'sin(x)", "a sin(x)"},
        {"a+⟦x⟧←⌫", "a¦x", "a x"},
        {"a⟦sin(⟧⌫⌫⌫⌫b", "ab¦", "ab"},
    };
    for (const Example& example : examples) {
        INFO(example.keys);
        Editor editor("", names());
        press(editor, example.keys);
        CHECK(shown(editor) == example.seen);
        CHECK(editor.text() == example.text);
        // The text alone says the same.
        CHECK(look_same(read_typed(editor.text(), names()), editor.row()));
    }

    // What is selected goes into the parentheses.
    const Example selected[] = {
        {"x+1⇐⇐⇐⟦sin(⟧", "'sin(x+1)¦", "sin(x+1)"},
        {"2x+1←←⇐⟦sin(⟧²", "2'sin(x)^{2}¦+1", "2sin(x)^2+1"},
        {"x+1⇐⇐⇐⟦root(⟧3", "[3¦]√{x+1}", "root(x+1,3)"},
        {"x+1⇐⇐⇐⟦∫⟧0", "∫{0¦,□}{x+1 dx}", "∫(x+1,0,)"},
        {"5⇐⟦nCr(⟧2", "C[5;2¦]", "nCr(5,2)"},
        {"x+1⇐⇐⇐⟦abs(⟧", "|x+1|¦", "abs(x+1)"},
        {"x+1⇐⟦x⟧", "x+x¦", "x+x"},
        // But what is not one value is replaced, as if any letter was typed.
        {"y=x⇐⇐⇐⟦sin(⟧", "'sin(¦□⟩", "sin()"},
        {"3,5⇐⇐⇐⟦sin(⟧", "'sin(¦□⟩", "sin()"},
        {"X<3⇐⇐⇐⟦P(⟧", "P(X<3)¦", "P(X<3)"},
        {"3,5,8⇐⇐⇐⇐⇐⟦mean(⟧", "'mean(3,5,8)¦", "mean(3,5,8)"},
        {"[3,5]⇐⟦sum(⟧", "'sum([3,5])¦", "sum([3,5])"},
    };
    for (const Example& example : selected) {
        INFO(example.keys);
        Editor editor("", names());
        press(editor, example.keys);
        CHECK(shown(editor) == example.seen);
        CHECK(editor.text() == example.text);
    }

    // Names that the sheet defines later do not join them.
    Editor later("", {});
    press(later, "a⟦x⟧");
    later.set_names({.variables = {"ax", "a"}}, "x");
    CHECK(later.text() == "a x");
    CHECK(shown(later) == "ax¦");
    press(later, "+1");
    CHECK(later.text() == "a x+1");

    // A full line stays as it is.
    Editor full(std::string(calc::expr::kMaxInputLength - 2, '1'));
    const std::string before = full.text();
    CHECK_FALSE(type_name(full, "sin("));
    CHECK_FALSE(type_name(full, "normalcdf("));
    CHECK(full.text() == before);
}

TEST_CASE("Typed: a square is a finished exponent") {
    struct Example {
        std::string_view keys;
        std::string_view seen;
        std::string_view text;
    };
    const Example examples[] = {
        {"x²", "x^{2}¦", "x^2"},
        {"x²3", "x^{2}•3¦", "x^2*3"},
        {"x²a", "x^{2}a¦", "x^2 a"},
        {"x²²", "(x^{2})^{2}¦", "(x^2)^2"},
        {"2x²²", "2(x^{2})^{2}¦", "2(x^2)^2"},
        {"(x+1)²", "(x+1)^{2}¦", "(x+1)^2"},
        {"(1/2)²", "({1/2})^{2}¦", "(1/2)^2"},
        {"1/2→²", "({1/2})^{2}¦", "(1/2)^2"},
        // Below a line or in an exponent it is there, as in the text e^x²
        {"1/x²+1", "{1/x^{2}}+1¦", "1/(x^2)+1"},
        {"1/(2x)²", "{1/(2x)^{2}¦}", "1/((2x)^2)"},
        {"e^-x²", "e^{~−x^{2}¦}", "e^(-x^2)"},
        {"√x²", "√{x^{2}¦}", "√(x^2)"},
        {"x_max²", "x₋m₋a₋x^{2}¦", "x_max^2"},
        {"f'²", "f′^{2}¦", "f'^2"},
        {"30°²", "30°^{2}¦", "30°^2"},
        {"sin²x", "'sin^{2}x¦", "sin^2 x"},
        {"x²⌫⌫", "x¦", "x"},
        {"x+1⇐⇐⇐²", "(x+1)^{2}¦", "(x+1)^2"},
        {"2+x⇐²", "2+x^{2}¦", "2+x^2"},
        {"x+1⇐⇐⇐³", "(x+1)^{3}¦", "(x+1)^3"},
    };
    for (const Example& example : examples) {
        INFO(example.keys);
        Editor editor("", names());
        press(editor, example.keys);
        CHECK(shown(editor) == example.seen);
        CHECK(editor.text() == example.text);
    }
}

TEST_CASE("Typed: from one end of an integral to the other") {
    Editor editor("∫(x^2-2,-sqrt(2),sqrt(2))");
    REQUIRE(editor.select_lower_end());
    CHECK(editor.copy() == "-sqrt(2)");
    // Typing replaces it, and Tab goes to the upper end
    press(editor, "0⇥");
    CHECK(editor.text() == "∫(x^2-2,0,sqrt(2))");
    CHECK(editor.copy() == "sqrt(2)");
    press(editor, "⇤");
    CHECK(editor.copy() == "0");
    press(editor, "⇥1/2");
    CHECK(shown(editor) == "∫{0,{1/2¦}}{x^{2}−2 dx}");
    // From the upper end, Tab leaves the integral, and so does ⇧Tab from the lower one
    CHECK_FALSE(editor.move_to_box(true));
    CHECK(editor.move_to_box(false));
    CHECK_FALSE(editor.move_to_box(false));
    CHECK(editor.copy() == "0");

    // An empty box in the ends comes first, and one behind them later
    editor = Editor("∫(,0,1/)");
    REQUIRE(editor.select_lower_end());
    press(editor, "⇥");
    CHECK(shown(editor) == "∫{0,{1/¦□}}{□ dx}");
    press(editor, "4⇤⇥");
    CHECK(editor.copy() == "1/4");
    press(editor, "⇥x");
    CHECK(shown(editor) == "∫{0,{1/4}}{x¦ dx}");

    // The integral need not be first in the line, but it must be there
    editor = Editor("a=∫(x,,1)");
    REQUIRE(editor.select_lower_end());
    CHECK(editor.copy().empty());
    CHECK(shown(editor) == "a=∫{¦□,1}{x dx}");
    editor = Editor("1/2");
    CHECK_FALSE(editor.select_lower_end());
    CHECK(shown(editor) == "{1/2}¦");
}

TEST_CASE("Typed: a space only stays between two names or numbers") {
    Editor editor("", names());
    press(editor, "y = m x + 2 (a - 1)");
    CHECK(editor.text() == "y=m x+2(a-1)");
}

TEST_CASE("Typed: one line becomes two, and two become one") {
    Editor editor("y=x+1/2");
    press(editor, "←");
    CHECK_FALSE(editor.split().has_value());  // in the denominator
    editor.put_caret({.at = 3});
    REQUIRE(editor.split().has_value());
    CHECK(editor.split()->first == "y=x");
    CHECK(editor.split()->second == "+1/2");

    Editor line("y=x");
    line.paste("+1/2", false);
    CHECK(shown(line) == "y=x¦+{1/2}");
}

TEST_CASE("Typed: the equations of a system are one below the other") {
    struct Example {
        std::string_view keys;
        std::string_view seen;
        std::string_view text;
    };
    const Example examples[] = {
        // After the comma behind an equation with two unknowns, the next one is expected
        {"2x+y=5", "2x+y=5¦", "2x+y=5"},
        {"2x+y=5,", "2x+y=5↵¦", "2x+y=5,"},
        {"2x+y=5,x", "2x+y=5↵x¦", "2x+y=5,x"},
        {"2x+y=5,x-y=1", "2x+y=5↵x−y=1¦", "2x+y=5,x-y=1"},
        {"x+y+z=6,x-y=1,y+z", "x+y+z=6↵x−y=1↵y+z¦", "x+y+z=6,x-y=1,y+z"},
        {"x/2+y=5,x-y/3=1", "{x/2}+y=5↵x−{y/3}=1¦", "x/2+y=5,x-y/3=1"},
        // But a range is not
        {"2x+y=5,x>", "2x+y=5,x>¦", "2x+y=5,x>"},
        {"2x+y=5,0<x<2", "2x+y=5,0<x<2¦", "2x+y=5,0<x<2"},
        // y = 2x + 1 is most likely a curve, until there is another =
        {"y=2x+1,", "y=2x+1,¦", "y=2x+1,"},
        {"y=2x+1,y", "y=2x+1,y¦", "y=2x+1,y"},
        {"y=2x+1,y=", "y=2x+1↵y=¦", "y=2x+1,y="},
        {"y=x^2,0<x<3", "y=x^{2},0<x<3¦", "y=x^2,0<x<3"},
        {"f(x)=ax+b,", "f(x)=ax+b,¦", "f(x)=ax+b,"},
        {"x^2=2,", "x^{2}=2,¦", "x^2=2,"},
        {"ax=2,", "ax=2,¦", "ax=2,"},  // a has a value
        // Names and what they are, two conditions of a random variable, and a number with a comma
        {"m=2,w=3", "m=2,w=3¦", "m=2,w=3"},
        {"m=2w,w=3", "m=2w↵w=3¦", "m=2w,w=3"},
        {"P(X<m)=0.1,P(X>9)=0.3", "P(X<m)=0.1,P(X>9)=0.3¦", "P(X<m)=0.1,P(X>9)=0.3"},
        {"x+y=1,000", "x+y=1,000¦", "x+y=1,000"},
        // The comma of a list is not between equations
        {"x+y=[1,2]", "x+y=[1,2]¦", "x+y=[1,2]"},
        // ⌫ at the start of a row, and the other keys that move the cursor
        {"2x+y=5,x-y=1←←←←←⌫", "2x+y=5¦x−y=1", "2x+y=5x-y=1"},
        {"2x+y=5,x-y=1⇱", "2x+y=5↵¦x−y=1", "2x+y=5,x-y=1"},
        {"2x+y=5,x-y=1⇱⇱", "¦2x+y=5↵x−y=1", "2x+y=5,x-y=1"},
        {"2x+y=5,x-y=1⇱⇱⇲", "2x+y=5¦↵x−y=1", "2x+y=5,x-y=1"},
        {"2x+y=5,x-y=1⇱⇱⇲⇲", "2x+y=5↵x−y=1¦", "2x+y=5,x-y=1"},
        {"2x+y=5,x-y=1↑", "¦2x+y=5↵x−y=1", "2x+y=5,x-y=1"},
        {"2x+y=5,x-y=1↑↑↓", "2x+y=5↵¦x−y=1", "2x+y=5,x-y=1"},
        {"x-y=1,x/2+y=5⇱→→→↑", "x−y=1↵{¦x/2}+y=5", "x-y=1,x/2+y=5"},
        {"x-y=1,x/2+y=5⇱→→→↑↑", "¦x−y=1↵{x/2}+y=5", "x-y=1,x/2+y=5"},
        // Tab goes to an empty row, and what is typed goes into the row with the cursor
        {"x+y=1,⇱⇱⇥", "x+y=1↵¦", "x+y=1,"},
        {"x+y=1,x-y=2⇱⇱⇲+z", "x+y=1+z¦↵x−y=2", "x+y=1+z,x-y=2"},
        {"x+y=1,x-y=2⇱⇱⇲,", "x+y=1↵¦↵x−y=2", "x+y=1,,x-y=2"},
    };
    for (const Example& example : examples) {
        INFO(example.keys);
        Editor editor("", names());
        press(editor, example.keys);
        CHECK(shown(editor) == example.seen);
        CHECK(editor.text() == example.text);
        CHECK(shown(read_typed(editor.text(), names())) == shown(editor.row()));
    }

    // Return does not break a system in the middle.
    Editor editor("2x+y=5,x-y=1", names());
    REQUIRE(editor.split().has_value());
    CHECK(editor.split()->second.empty());
    press(editor, "⇱");
    CHECK_FALSE(editor.split().has_value());
    press(editor, "⇱");
    REQUIRE(editor.split().has_value());
    CHECK(editor.split()->first.empty());
}

TEST_CASE("Typed: θ and π stay what they are beside a name that is pasted") {
    struct Example {
        std::string_view before;
        std::string_view pasted;
        std::string_view behind;
        std::string_view text;
    };
    const Example examples[] = {
        {"theta", "radius^2", "", "theta radius^2"},
        {"2pi", "speed", "", "2pi speed"},
        {"", "theta", "radius", "theta radius"},
        {"speed", "pi", "radius", "speed pi radius"},
        {"theta", "x", "", "theta x"},
        {"theta", "_max", "", "theta_max"},
        {"rad", "ius", "", "radius"},  // other letters make one name, as if they were typed
    };
    for (const Example& example : examples) {
        INFO(example.before << " | " << example.pasted << " | " << example.behind);
        Editor editor(example.before);  // none of the names has a value
        editor.paste(example.behind, false);
        const std::size_t seam = editor.number_of(editor.caret());
        editor.paste(example.pasted, false);
        CHECK(editor.text() == example.text);
        CHECK(editor.number_of(editor.caret()) == seam);
    }
}

TEST_CASE("Typed: the names of the sheet can change") {
    Editor editor("", names());
    press(editor, "2ab");
    CHECK(shown(editor) == "2ab¦");
    editor.set_names({.variables = {"ab"}}, "x");
    CHECK(shown(editor) == "2\"ab¦");
    CHECK(editor.text() == "2ab");
    // A space keeps the letters apart: they are not the name.
    Editor apart("a b", {.variables = {"ab"}});
    CHECK(shown(apart) == "ab¦");
}

namespace {

// Types a formula into a line below `definitions`. It must look as its text does, and what is
// calculated from the text that the editor writes must be the same as from the formula itself.
Editor typed_below(const std::vector<std::string>& definitions, const Names& names,
                   std::string_view formula, calc::expr::AngleMode angle_mode) {
    Editor editor("", names);
    press(editor, formula);
    CHECK(look_same(editor.row(), read_typed(formula, names)));

    std::vector<std::string> lines = definitions;
    lines.emplace_back(formula);
    lines.push_back(editor.text());
    const calc::sheet::Sheet sheet(lines, angle_mode);
    const std::size_t i = definitions.size();
    INFO(editor.text() << ": " << sheet.lines()[i + 1].problem.message);
    CHECK(sheet.lines()[i].kind == sheet.lines()[i + 1].kind);
    CHECK(sheet.lines()[i].problem.message == sheet.lines()[i + 1].problem.message);
    if (const auto value = sheet.lines()[i].value) {
        REQUIRE(sheet.lines()[i + 1].value.has_value());
        CHECK(std::abs(*value - *sheet.lines()[i + 1].value) <= 1e-12 * std::abs(*value));
    }
    for (const double x : {0.3, 1.7, 4.2}) {
        const double one = sheet.value_at(i, x);
        const double other = sheet.value_at(i + 1, x);
        CHECK(std::isnan(one) == std::isnan(other));
        if (!std::isnan(one)) CHECK(std::abs(one - other) <= 1e-12 * std::abs(one));
    }
    return editor;
}

}  // namespace

TEST_CASE("Typed: functions of the sheet in each other, and angles") {
    const std::vector<std::string> definitions{"f(x) = x^2 + 1", "g(x) = 2x - 3", "u(x) = sin(x)",
                                               "v(x) = ln(x)",   "a = 2",         "theta = 40"};
    const Names names{.variables = {"a", "theta"}, .functions = {"f", "g", "u", "v"}};
    for (const std::string_view formula :
         {"f(g(x))",     "g(f(x))",        "f(f(x))",          "f(g(f(2)))",
          "u(v(x))",     "f(x)g(x)",       "f(x)/g(x)",        "1/f(x)",
          "f(1/x)",      "f(x/2)",         "f(x)^2+g(x)^2",    "2^g(x)",
          "f(e^x)",      "e^f(x)",         "f(sqrt(x))",       "sqrt(f(x))",
          "f(|x|)",      "|f(x)|",         "f'(g(x))",         "f'(g(x))*g'(x)",
          "f(a)f(a)",    "af(x)",          "xf(g(x))",         "f(sin(x))",
          "sin(f(x)/2)", "∫(f(g(x)),0,a)", "f(∫(x,0,2))",      "root(f(x),3)",
          "f(k(x))",     "v(f(x)-9)",      "sin(30°)",         "sin30°",
          "cos 60°",     "sin^2(30°)",     "sin(30°)^2",       "u(30°)",
          "sin(theta°)", "sin(theta)",     "tan(theta/2)",     "sin(a*30°)",
          "sin(2x+30°)", "sin(x°)",        "180°/pi",          "asin(1/2)",
          "arcsin(1/2)", "sin^-1(1/2)",    "sin(asin(1/2))+a", "acos(cos(200°))"}) {
        INFO(formula);
        typed_below(definitions, names, formula, calc::expr::AngleMode::Radians);
        typed_below(definitions, names, formula, calc::expr::AngleMode::Degrees);
    }
}

TEST_CASE("Typed: y', and the derivative of what is in parentheses") {
    const std::vector<std::string> definitions{"y = x^3 + 1", "f(x) = x^2 + 1", "a = 2"};
    const Names names{.variables = {"a"}, .functions = {"f"}, .y = true};
    for (const std::string_view formula : {"y'",
                                           "y''",
                                           "y'(2)",
                                           "y(2)",
                                           "y'(a)",
                                           "xy'",
                                           "x y'+1",
                                           "y'(2x)",
                                           "y'x",
                                           "2y'",
                                           "ay'",
                                           "y'=3",
                                           "y'/2",
                                           "1/y'",
                                           "y'^2",
                                           "e^y'",
                                           "sqrt(y')",
                                           "f(y')",
                                           "y'(2)/y(2)",
                                           "y'(1/x)",
                                           "(x^2)'",
                                           "(x^2)''",
                                           "(1/x)'",
                                           "(1/x)'+1",
                                           "2(x^2-1)'",
                                           "sin(x)'",
                                           "sqrt(x)'",
                                           "|x|'",
                                           "(x+1)/(x-1)'",
                                           "((x+1)/(x-1))'",
                                           "f(x)+(x^3)'",
                                           "(f(2x))'",
                                           "(x^2)'^2",
                                           "x(x^2)'",
                                           "e^(x^2)'",
                                           "(x^2)'/2",
                                           "((x^3)'+x)'",
                                           "root(x,3)'",
                                           "(x^2)'*(x+1)",
                                           "y'*(x+1)",
                                           "int(y,0,1)",
                                           "int(y',0,a)",
                                           "int(xy,0,1)",
                                           "int(y,0,1)^2",
                                           "int(y dx,0,1)",
                                           "int(y dy,0,1)",
                                           "int(y,y,0,1)",
                                           "int((x^2)',0,2)"}) {
        INFO(formula);
        Editor editor = typed_below(definitions, names, formula, calc::expr::AngleMode::Radians);
        for (int k = 0; k < 40 && !editor.text().empty(); ++k) editor.erase();
        CHECK(editor.text().empty());
    }

    // The dx that is seen is the one that is calculated: ∫ y dx, if a line says what y is.
    CHECK(shown(read_typed("int(y,0,1)", names)) == "∫{0,1}{y dx}");
    CHECK(shown(read_typed("int(y,0,1)", {})) == "∫{0,1}{y dy}");
}

TEST_CASE("Typed: a formula typed key by key is worth what its text is worth") {
    const std::vector<std::string> definitions{"a = 1.5",  "b = -4",     "c = 0.7",       "k = 3",
                                               "r = 0.4",  "g = 9.8",    "h = 2.3",       "n = 5",
                                               "t = 0.25", "radius = 6", "f(t) = t^3 - t"};
    for (const std::string_view formula : kFormulas) {
        INFO(formula);
        Editor editor = typed_below(definitions, names(), formula, calc::expr::AngleMode::Radians);

        // ⌫ always gets to an empty line, with about one key for each sign.
        std::size_t count = 0;
        while (!editor.text().empty() && count < 2 * formula.size() + 8) {
            editor.erase();
            ++count;
        }
        CHECK(editor.text().empty());
    }
}

namespace {

// All signs of a line in their order, without the · that nobody typed and without parentheses that
// are only there for a fraction, as in (1/2)².
std::string signs_of(const TypedRow& row) {
    std::string all;
    for (const TypedItem& item : row.items) {
        if (item.added) continue;
        if (item.rows.empty()) {
            all += item.text;
            continue;
        }
        const TypedRow& first = item.rows[0];
        const bool only_fraction = item.kind == TypedKind::Parentheses && item.rows.size() == 1 &&
                                   first.items.size() == 1 &&
                                   first.items[0].kind == TypedKind::Fraction;
        if (!only_fraction) all += "[" + std::to_string(static_cast<int>(item.kind));
        for (const TypedRow& part : item.rows) all += signs_of(part) + (only_fraction ? "" : ";");
        if (!only_fraction) all += "]";
    }
    return all;
}

}  // namespace

TEST_CASE("Typed: in the middle of a line, nothing else moves") {
    for (const std::string_view formula : kFormulas) {
        const Editor start(formula, names());
        for (const Place& place : places_of(start)) {
            for (const std::string_view key : {"x", "3", "+", "-", "="}) {
                if (key == "=" && !place.way.empty()) continue;  // that one leaves the fraction
                Editor editor = start;
                editor.put_caret(place);
                TypedRow wanted = editor.row();
                TypedRow* row = &wanted;
                for (std::size_t i = 0; i < place.way.size(); i += 2) {
                    row = &row->items[place.way[i]].rows[place.way[i + 1]];
                }
                row->items.insert(
                    row->items.begin() + static_cast<std::ptrdiff_t>(place.at),
                    {.kind = TypedKind::Letter, .text = key == "-" ? "−" : std::string(key)});
                editor.type(key);
                if (signs_of(editor.row()) != signs_of(wanted)) {
                    FAIL_CHECK(formula << " with " << key << ": " << shown(editor));
                }
                editor.erase();
                if (signs_of(editor.row()) != signs_of(start.row())) {
                    FAIL_CHECK(formula << " with " << key << ", then ⌫: " << shown(editor));
                }
            }
        }
    }
}

TEST_CASE("Typed: any keys in any order") {
    const std::vector<std::string_view> keys{
        "x",          "a",       "b",   "2",   "3",   ".",    "e",      "p",   "i",       "n",
        "t",          "s",       "q",   "r",   "f",   "+",    "-",      "*",   "/",       "/",
        "^",          "^",       "(",   "(",   ")",   ")",    "|",      ",",   "=",       "<",
        "'",          "°",       "√",   "∫",   " ",   " ",    "⌫",      "⌫",   "⌦",       "←",
        "←",          "→",       "⇐",   "⇒",   "⇥",   "⇤",    "⏎",      "_",   "0",       "$",
        "y",          "~",       "!",   "C",   "nCr", "nPr(", "X",      "P(",  "N(",      "⇓",
        "[",          "[",       "]",   "{",   "}",   "…",    ".",      "L",   "L[",      "mean(",
        "histogram(", "²",       "²",   "⟦x⟧", "⟦e⟧", "⟦π⟧",  "⟦sin(⟧", "⟦∫⟧", "⟦root(⟧", "⟦nCr(⟧",
        "⟦abs(⟧",     "⟦mean(⟧", "⇱",   "⇲",   "↑",   "↓",    ";",      ";",   "A",       "^T",
        "ᵀ",          "⁻¹",      "▦22", "▦13", "▦31", "det",  "⟦det(⟧"};
    const std::vector<std::string_view> starts{"",
                                               "(x+1)/(2x)",
                                               "int(x^2,0,1)",
                                               "e^2x",
                                               "|x|/2",
                                               "root(8,3)",
                                               "y=x^2,0<x<1",
                                               "(1/2)^2",
                                               "f(x,a)",
                                               "2radius",
                                               "nCr(10,3)^2",
                                               "1-P(X<3)",
                                               "X~N(0,1)",
                                               "2x!+nPr(n,2)",
                                               "[1,2/3,x]/2",
                                               "[1...9]^2",
                                               "L[2]+1",
                                               "mean(L)",
                                               "histogram(L,5)",
                                               "2x+y=5,x-y=1",
                                               "x/2=1,x=,y=x",
                                               "x+y=1,",
                                               "A=[2,1;1,-1]",
                                               "[2,1;1,-1]^-1",
                                               "[[1,2,3]]A^T",
                                               "2[1/2;x^2;]/3"};
    std::mt19937 random(test_seed(21));  // the same keys each time
    const auto one_of = [&random](const auto& all) { return all[random() % all.size()]; };
    for (int round = 0; round < 1500; ++round) {
        Names names = ::names();
        names.y = round % 2 == 1;  // whether a line says what y is
        if (round % 3 == 1) names.randoms = {"X"};
        if (round % 5 > 1) names.variables.insert("L");
        Editor editor(one_of(starts), names);
        std::string pressed(editor.text());
        std::size_t changes = 0;
        for (int k = 0; k < 12; ++k) {
            const std::string_view key = one_of(keys);
            pressed += " ";
            pressed += key;
            const std::string before = editor.text();
            const std::size_t place = editor.number_of(editor.caret());
            press(editor, key);
            const std::size_t signs =
                calc::expr::decode_utf8(key, 0).length == key.size() || key == "⁻¹"
                    ? 1
                    : key.size();  // "nCr" is typed as three keys
            // A step to undo has no more changes than there were since the cursor has moved. An nCr
            // that is typed over a selected one leaves the text as it was, too.
            // ↑ and ↓ do nothing where there is no row above or below.
            const bool stayed =
                (key == "↑" || key == "↓") && editor.number_of(editor.caret()) == place;
            if (editor.text() == before && key != "⇓" && !stayed) changes = signs > 1 ? signs : 0;
            if (editor.same_step() > changes + signs - 1) {
                FAIL_CHECK(pressed << ": " << editor.same_step());
            }
            if (editor.text() != before) changes += signs;
            // What is seen is what is saved and calculated.
            const auto written = write_typed(editor.row());
            const TypedRow again = read_typed(written.text, names, "x", true, written.added);
            const Place caret = editor.place(editor.number_of(editor.caret()));
            if (!look_same(again, editor.row()) || caret != editor.caret()) {
                FAIL_CHECK(pressed << ": " << shown(editor) << " is not " << written.text);
                break;
            }
        }
        // ⌫ deletes everything. Something can still be behind the cursor at the start of the line:
        // without the 3 of root(8,2,3), the 2 is in the index, which comes before the 8.
        editor.move_to_end(true);
        for (int k = 0; k < 400 && !editor.text().empty(); ++k) {
            if (!editor.erase()) editor.move_to_end(true);
        }
        if (!editor.text().empty()) FAIL_CHECK(pressed << ": ⌫ ends at " << shown(editor));
    }
}

TEST_CASE("Typed: lines that are too long or too deep") {
    // A line does not grow over 1000 bytes, but everything in it can be deleted.
    std::string almost;
    while (almost.size() < 990) almost += "x+";
    Editor editor(almost);
    while (editor.type("x") && editor.type("+")) CHECK(editor.text().size() <= 1000);
    CHECK(editor.text().size() == 1000);
    CHECK_FALSE(editor.paste("1/2"));
    CHECK(editor.text().size() == 1000);
    CHECK(editor.erase());
    CHECK(editor.text().size() == 999);

    // Texts from elsewhere, such as another program's file
    for (const std::string_view piece :
         {"(", "|", "^", "1/", "x^", "√", "∫(", "sin ", "1/(", "-", "xy", "π", " "}) {
        INFO(piece);
        std::string text;
        while (text.size() < 1000) text += piece;
        Editor deep(text);
        deep.type("x");
        CHECK(deep.erase());
        while (text.size() < 10000) text += piece;
        Editor long_line(text);
        CHECK(long_line.text() == text);
        CHECK_FALSE(long_line.type("x"));
        CHECK(long_line.erase());
        CHECK(long_line.text().size() < text.size());
        CHECK(text.starts_with(long_line.text()));
    }
}

TEST_CASE("Typed: the C interface, as the Mac app uses it") {
    const char* lines[] = {"radius = 3.7", "x^2/3"};
    CalcSheet* sheet = calc_sheet_create(lines, std::size(lines), false, nullptr, 0, nullptr);
    const CalcTypedRow typed = calc_sheet_line(sheet, 1).typed;
    REQUIRE(typed.count == 1);
    CHECK(typed.items[0].kind == CalcTypedFraction);
    REQUIRE(typed.items[0].row_count == 2);
    const CalcTypedRow& above = typed.items[0].rows[0];
    REQUIRE(above.count == 2);
    CHECK(std::string_view(above.items[0].text) == "x");
    CHECK(above.items[1].kind == CalcTypedPower);
    // The places are counted from left to right: before the fraction, before x, before the
    // exponent, in it before the 2 and behind it, behind the exponent, before the 3, behind it, and
    // behind the fraction.
    CHECK(typed.items[0].place == 0);
    CHECK(above.items[0].place == 1);
    CHECK(above.items[1].place == 2);
    CHECK(above.items[1].rows[0].items[0].place == 3);
    CHECK(above.items[1].rows[0].end == 4);
    CHECK(above.end == 5);
    CHECK(typed.items[0].rows[1].items[0].place == 6);
    CHECK(typed.items[0].rows[1].end == 7);
    CHECK(typed.end == 8);

    CalcEditor* editor = calc_editor_create("x^2/3");
    calc_editor_set_names(editor, sheet, 1);
    CHECK(calc_editor_state(editor).caret == 8);
    std::size_t place = 0;
    CHECK_FALSE(calc_editor_row_beside(editor, true, &place));
    CHECK(calc_editor_do(editor, CalcEditorLeft));
    REQUIRE(calc_editor_row_beside(editor, true, &place));
    CHECK(place == 1);
    calc_editor_put_caret(editor, 5);
    calc_editor_type(editor, "+");
    calc_editor_type(editor, "1");
    CHECK(std::string_view(calc_editor_state(editor).text) == "(x^2+1)/3");
    calc_editor_select(editor, 1, 2);
    CHECK(std::string_view(calc_editor_state(editor).selected_text) == "x");
    calc_editor_paste(editor, "radius", true);
    CHECK(std::string_view(calc_editor_state(editor).text) == "(radius^2+1)/3");
    CHECK(calc_editor_do(editor, CalcEditorSelectAll));
    CHECK(calc_editor_do(editor, CalcEditorErase));
    CHECK(std::string_view(calc_editor_state(editor).text).empty());
    CHECK_FALSE(calc_editor_do(editor, CalcEditorErase));
    calc_editor_type(editor, "2");
    calc_editor_type(editor, ".");
    calc_editor_type(editor, "5");
    CHECK(calc_editor_state(editor).same_step == 2);
    calc_editor_type(editor, "a");
    CHECK(calc_editor_state(editor).same_step == 0);
    calc_editor_type(editor, " ");
    CHECK(calc_editor_state(editor).after_space);

    // A copy, as Undo uses it, goes on like the editor that it was made from: a + leaves the
    // exponent, although the cursor is in it, and the ) that nobody typed stays gray.
    calc_editor_do(editor, CalcEditorSelectAll);
    calc_editor_do(editor, CalcEditorErase);
    for (const char* key : {"(", "x", "^", "2"}) calc_editor_type(editor, key);
    CalcEditor* copy = calc_editor_copy(editor);
    calc_editor_do(editor, CalcEditorErase);
    calc_editor_destroy(editor);
    calc_editor_set_names(copy, sheet, 1);
    CHECK(calc_editor_state(copy).row.items[0].open);
    calc_editor_type(copy, "+");
    CHECK(std::string_view(calc_editor_state(copy).text) == "(x^2+)");

    // A matrix: its boxes one row after the other
    CHECK(calc_editor_expects_value(copy));
    CHECK(calc_editor_put_matrix(copy, 2, 3));
    std::size_t rows = 0;
    std::size_t columns = 0;
    CHECK(calc_editor_matrix_size(copy, &rows, &columns));
    CHECK(rows == 2);
    CHECK(columns == 3);
    const CalcEditorState state = calc_editor_state(copy);
    CHECK(std::string_view(state.text) == "(x^2+[,,;,,])");
    const CalcTypedItem& matrix = state.row.items[0].rows[0].items[3];
    CHECK(matrix.kind == CalcTypedMatrix);
    CHECK(std::string_view(matrix.text) == "3");
    CHECK(matrix.row_count == 6);
    CHECK(state.caret == matrix.rows[0].end);
    calc_editor_do(copy, CalcEditorEnd);
    CHECK_FALSE(calc_editor_matrix_size(copy, &rows, &columns));
    calc_editor_destroy(copy);
    CHECK(std::string_view(calc_sheet_matrix_name(sheet)) == "A");
    calc_sheet_destroy(sheet);
}

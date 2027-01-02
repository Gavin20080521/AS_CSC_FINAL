// Tests for the names that are offered while one types (completion.hpp; docs/07-mac-app.md,
// section 3, step 21).

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/expr/limits.hpp"
#include "calc/expr/utf8.hpp"
#include "calc/sheet/completion.hpp"
#include "calc/sheet/editor.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc_sheet.h"

namespace {

using calc::sheet::Completion;
using calc::sheet::Completions;
using calc::sheet::completions;
using calc::sheet::Editor;
using calc::sheet::Sheet;
using calc::stats::DistributionKind;

std::vector<std::string> definitions() {
    return {"radius = 3.7",   "ratio(x) = x/2", "a = 1.5",   "c = 2",
            "theta_max = 40", "Rate = 1/3",     "v_max = 9", "s"};
}

// The line below them while it is typed: ← and ⌫ are keys too.
struct Typing {
    std::vector<std::string> lines;
    Editor editor{};
    Sheet sheet{{}, calc::expr::AngleMode::Radians};

    explicit Typing(std::string_view keys, std::vector<std::string> above = definitions())
        : lines(std::move(above)) {
        lines.emplace_back();
        look();
        for (std::size_t i = 0; i < keys.size();) {
            const std::size_t length = calc::expr::decode_utf8(keys, i).length;
            const std::string_view key = keys.substr(i, length);
            i += length;
            if (key == "←") {
                editor.move(false);
            } else if (key == "⌫") {
                editor.erase();
            } else {
                editor.type(key);
            }
            look();
        }
    }

    void look() {
        lines.back() = editor.text();
        sheet = Sheet(lines, calc::expr::AngleMode::Radians);
        editor.set_names(sheet.names(), sheet.lines().back().parameter);
    }

    std::vector<Completion> names() const {
        return completions(sheet, lines.size() - 1, editor).names;
    }
};

// The list, as "radius 3.7, √ Square root".
std::string list(const std::vector<Completion>& names) {
    std::string all;
    for (const Completion& name : names) {
        all +=
            (all.empty() ? "" : ", ") + name.name + (name.detail.empty() ? "" : " ") + name.detail;
    }
    return all;
}

// The text of the line after the first name of the list was typed. | is the cursor, and it is only
// there if it is not at the end of the line.
std::string first_typed(std::string_view keys) {
    Typing line(keys);
    const std::vector<Completion> names = line.names();
    if (names.empty()) return "nothing";
    if (!complete(line.editor, names[0])) return "full";
    const bool at_end =
        line.editor.caret().way.empty() && line.editor.caret().at == line.editor.row().items.size();
    return line.editor.text() + (at_end ? "" : "|");
}

}  // namespace

TEST_CASE("Completion: the names for the letters before the cursor") {
    struct Example {
        std::string_view keys;
        std::string_view list;
    };
    const std::string_view ra = "radius 3.7, ratio x/2, Rate 0.3333333333";
    const std::string_view degrees = "° Degrees, as in 30°";
    const Example examples[] = {
        // First those of the sheet, from top to bottom. The same letters, large or small, come
        // before others.
        {"ra", ra},
        {"rat", "ratio x/2, Rate 0.3333333333"},
        {"Ra", "Rate 0.3333333333, radius 3.7, ratio x/2"},
        {"RADIUS", "radius 3.7"},
        {"th", "θ_max 40"},
        {"v_m", "v_max 9"},
        // Then those that every sheet knows.
        {"sq", "√ Square root"},
        {"SQ", "√ Square root"},
        {"in", "∫ Integral"},
        {"ar",
         "arcsin Inverse sine, arccos Inverse cosine, arctan Inverse tangent, arg Angle, as in "
         "arg(1 + i)"},
        {"as", "asin Inverse sine"},
        {"co", "cos Cosine, conj Conjugate, as in conj(3 + 4i), count How many numbers there are"},
        {"ab", "|x| Absolute value"},
        {"lo", "log Logarithm with base 10"},
        {"An", "Ans The result above"},
        // Anywhere in a line
        {"2ra", ra},
        {"pira", ra},
        {"xsq", "√ Square root"},
        {"x^ra", ra},
        {"1/ra", ra},
        {"1/2ra", ra},
        {"√ra", ra},
        {"int(ra", ra},
        {"ratio(ra", ra},
        {"y=ra", ra},
        {"f(x)=x+ra", ra},
        {"g(t)=ra", ra},
        {"ra(←", ra},
        {"g(time)=2ti", "time"},
        // ° only behind something that can have it
        {"30de", degrees},
        {"30 deg", degrees},
        {"(a+1)de", degrees},
        {"xde", degrees},
        {"de", ""},
        // One letter is not enough, and a name that is complete needs no list.
        {"r", ""},
        {"v_", ""},
        {"radius", ""},
        {"ratio", ""},
        {"pi", ""},
        {"sin", ""},
        {"SIN", ""},
        {"ln", ""},
        // Nor do letters that all have a value: a c, 4 a c and e x
        {"a", ""},
        {"ac", ""},
        {"a^2-4ac", ""},
        {"ex", ""},
        // The cursor is not behind letters.
        {"", ""},
        {"12", ""},
        {"ra ", ""},
        {"ra+", ""},
        {"radi←", ""},
        // No name is like that.
        {"zq", ""},
        // The line itself gives this name.
        {"ra=3←←", ""},
        {"ra(x)=3←←←←←", ""},
    };
    for (const Example& example : examples) {
        INFO(example.keys);
        CHECK(list(Typing(example.keys).names()) == example.list);
    }
}

TEST_CASE("Completion: counting and probability") {
    struct Example {
        std::string_view keys;
        std::string_view list;
        std::string_view typed;  // the line after the first of them
    };
    const Example examples[] = {
        {"nor", "normalcdf P(a < X < b), normal, normalpdf Height of the normal curve",
         "normalcdf()"},
        {"norm", "normalcdf P(a < X < b), normal, normalpdf Height of the normal curve",
         "normalcdf()"},
        {"inv",
         "invNorm Its a in P(X < a) = 0.95, invBinom Its k in P(X ≤ k) = 0.9, invT Its a in P(T < "
         "a) = 0.95, invChi2 Its a in P(X < a) = 0.95, invF Its a in P(X < a) = 0.95",
         "invNorm()"},
        {"invN", "invNorm Its a in P(X < a) = 0.95", "invNorm()"},
        {"binom", "binompdf P(X = k), binomial, binomcdf P(X ≤ k), binomial", "binompdf()"},
        {"binomp", "binompdf P(X = k), binomial", "binompdf()"},
        {"geomet", "geometpdf P(X = k), geometric, geometcdf P(X ≤ k), geometric", "geometpdf()"},
        {"poiss", "poissonpdf P(X = k), Poisson, poissoncdf P(X ≤ k), Poisson", "poissonpdf()"},
        {"chi", "chi2cdf P(a < X < b), chi-squared, chi2pdf Height of the χ² curve", "chi2cdf()"},
        {"tcd", "tcdf P(a < T < b), Student’s t", "tcdf()"},
        {"Fcd", "Fcdf P(a < X < b), F", "Fcdf()"},
        {"nC", "nCr Ways to choose, as in 10 nCr 3", "nCr(,)"},
        {"nCr", "", "nCr"},
        {"10nC", "nCr Ways to choose, as in 10 nCr 3", "nCr(10,)"},
        {"10 nC", "nCr Ways to choose, as in 10 nCr 3", "nCr(10,)"},
        {"10 nP", "nPr Ways to choose in order, as in 10 nPr 3", "nPr(10,)"},
        {"10 nPr", "", "nPr(10,)"},
        {"5fa", "! Factorial, as in 5!", "5!"},
        {"x fac", "! Factorial, as in 5!", "x!"},
        {"fact", "", "fact"},
        {"me", "mean Mean, also E(X), median Median of a list", "mean()"},
        {"Va", "Var Variance, as in Var(X), varp Variance, population", "Var()"},
        {"st",
         "stdev Standard deviation, as in stdev(X), stdevp Standard deviation, population, stats "
         "Mean, deviations, quartiles",
         "stdev()"},
        {"std", "stdev Standard deviation, as in stdev(X), stdevp Standard deviation, population",
         "stdev()"},
        {"1-no", "", "1-no"},
        {"Y~No", "N(μ, σ) Normal", "Y~N()"},
        {"Y~N", "", "Y~N"},
        {"Y~Bin", "B(n, p) Binomial", "Y~B()"},
        {"Y~Ge", "Geo(p) Geometric", "Y~Geo()"},
        {"Y~Po", "", "Y~Po"},
        {"Y~ch", "χ²(ν) Chi-squared", "Y~chi2()"},
        {"Y~ex", "Exp(λ) Exponential", "Y~Exp()"},
        {"Y~un", "U(a, b) Uniform", "Y~U()"},
        {"Y~stu", "t(ν) Student’s t", "Y~t()"},
        {"Y~poi", "Po(λ) Poisson", "Y~Po()"},
        {"Y~normal", "N(μ, σ) Normal", "Y~N()"},
        {"di", "", "di"},
        {"norma2", "", "norma2"},
    };
    std::vector<std::string> above = definitions();
    above.emplace_back("X ~ N(100, 15)");
    for (const Example& example : examples) {
        INFO(example.keys);
        Typing line(example.keys, above);
        const std::vector<Completion> names = line.names();
        CHECK(list(names) == example.list);
        if (!names.empty()) CHECK(complete(line.editor, names[0]));
        CHECK(line.editor.text() == example.typed);
    }
    // Var(X) needs an X. Without one, these are those of a list.
    CHECK(list(Typing("Va").names()) == "var Variance, sample, varp Variance, population");
}

TEST_CASE("Completion: a name is typed as by hand") {
    struct Example {
        std::string_view keys;
        std::string_view text;
    };
    const Example examples[] = {
        {"ra", "radius"},
        {"RA", "radius"},
        {"2RA", "2radius"},
        {"k RA", "k radius"},
        {"pira", "pi radius"},
        {"th", "theta_max"},
        // Of a function the parentheses too, or the box, with the cursor inside
        {"rat", "ratio()|"},
        {"RATIO", "ratio()|"},
        {"as", "asin()|"},
        {"sq", "sqrt()|"},
        {"Sq", "sqrt()|"},
        {"xsq", "x sqrt()|"},
        {"in", "int(,,)|"},
        // It stays in its denominator, exponent or root.
        {"x^ra", "x^radius|"},
        {"1/ra", "1/radius|"},
        {"1/2ra", "1/2 radius"},
        {"√ra", "√radius|"},
        {"x^2 RA", "x^2 radius"},
        {"30de", "30°"},
        {"sin(30DE", "sin(30°)|"},
        // What is behind the cursor stays there.
        {"ra+1←←", "radius+1|"},
        {"rat+1←←", "ratio()+1|"},
        {"rat(3←←", "ratio(3)|"},
    };
    for (const Example& example : examples) {
        INFO(example.keys);
        CHECK(first_typed(example.keys) == example.text);
    }
}

TEST_CASE("Completion: where the letters begin") {
    struct Example {
        std::string_view keys;
        std::size_t start;  // the places for the cursor are counted from left to right
    };
    const Example examples[] = {
        {"ra", 0},
        {"2ra", 1},
        {"a ra", 1},
        {"pira", 1},
        {"xsq", 1},
        {"30de", 2},
        {"k+ra", 2},
        {"3v_m", 1},
        {"2theta_", 1},
        {"y=ra", 2},
        {"1/2ra", 5},
        {"ra+1←←", 0},
        {"2ra^2←←", 1},
        // In the exponent, below the line, and under the root
        {"x^ra", 2},
        {"2/ra", 3},
        {"√ra", 1},
    };
    for (const Example& example : examples) {
        INFO(example.keys);
        Typing line(example.keys);
        const Completions found = completions(line.sheet, line.lines.size() - 1, line.editor);
        CHECK(!found.names.empty());
        CHECK(line.editor.number_of(found.start) == example.start);
    }
}

TEST_CASE("Completion: no more than five names, and each once") {
    Typing line("ap", {"apple = 1", "apricot = 2", "april = 3", "apple = 4", "apron = 5",
                       "aptitude = 6", "apex = 7"});
    CHECK(list(line.names()) == "apple 1, apricot 2, april 3, apron 5, aptitude 6");
}

TEST_CASE("Completion: a line without a value has a name too") {
    const std::vector<std::string> lines{"half = ", "half_wrong = 1/0", "halfway(x) = 2x + 1"};
    CHECK(list(Typing("ha", lines).names()) == "half, half_wrong, halfway 2x + 1");
}

TEST_CASE("Completion: a full line takes no name, and stays as it is") {
    Typing line(std::string(calc::expr::kMaxInputLength - 3, '1') + "+ra");
    const std::vector<Completion> names = line.names();
    REQUIRE(!names.empty());
    const std::string before = line.editor.text();
    CHECK(!complete(line.editor, names[0]));
    CHECK(line.editor.text() == before);
}

TEST_CASE("Completion: distributions that have a key of their own") {
    using enum DistributionKind;
    struct Example {
        std::vector<std::string> above;
        std::string_view keys;
        DistributionKind kind;
        // With a 1 that is typed behind the key, and so into its parentheses. Empty if the key does
        // nothing there.
        std::string_view text;
    };
    const Example examples[] = {
        // An empty line gets all of it, with a letter that means nothing yet.
        {{}, "", Normal, "X~N(1)"},
        {{}, "", ChiSquared, "X~chi2(1)"},
        {{}, "", Student, "T~t(1)"},
        {{"X ~ N(0, 1)", "Y = 2"}, "", Normal, "W~N(1)"},
        {{"N = 5"}, "", Normal, "X~N(1)"},
        // A letter alone is the one of the variable, unless it means something already.
        {{}, "X", Normal, "X~N(1)"},
        {{}, "Z", Binomial, "Z~B(1)"},
        {{"X = 2"}, "X", Normal, ""},
        {{"X ~ N(0, 1)"}, "X", Normal, ""},
        {{}, "x", Normal, ""},
        {{}, "2", Normal, ""},
        // Behind the ~ there is only the distribution.
        {{}, "X~", Poisson, "X~Po(1)"},
        {{"X ~ N(0, 1)"}, "Y~", Fisher, "Y~F(1)"},
        {{}, "weight~", Uniform, "weight~U(1)"},
        // Anywhere else it means nothing.
        {{}, "2+", Normal, ""},
        {{}, "X~N", Normal, ""},
        {{}, "X~N(", Normal, ""},
        {{}, "X~N(0,1)", Normal, ""},
        {{}, "X←", Normal, ""},
        {{}, "X~←", Normal, ""},
        {{}, "P(X<3", Normal, ""},
        {{}, "1/", Normal, ""},
    };
    for (const Example& example : examples) {
        INFO("keys: " << example.keys << ", above: " << example.above.size());
        Typing line(example.keys, example.above);
        const std::string before = line.editor.text();
        const calc::sheet::Place caret = line.editor.caret();
        if (type_distribution(line.editor, line.sheet, line.lines.size() - 1, example.kind)) {
            line.look();
            line.editor.type("1");
            CHECK(line.editor.text() == example.text);
        } else {
            CHECK(example.text.empty());
            CHECK(line.editor.text() == before);
            CHECK(line.editor.caret() == caret);
        }
    }

    // Each of them is read as the distribution that it is.
    for (const calc::sheet::DistributionName& name : calc::sheet::distribution_names()) {
        INFO(name.title);
        Typing line("", {});
        REQUIRE(type_distribution(line.editor, line.sheet, 0, name.kind));
        const std::string_view numbers = name.start.substr(name.start.find('(') + 1);
        for (const char c : numbers.substr(0, numbers.size() - 1)) {
            line.look();
            line.editor.type(std::string(1, c));
        }
        line.look();
        REQUIRE(line.sheet.lines()[0].distribution.has_value());
        CHECK(line.sheet.lines()[0].distribution->kind == name.kind);
    }

    // What is selected makes room for it, and X ~ N(0, 1) is still about X then. But a new line
    // below it is not.
    Typing line("X~N(0,1)", {});
    Editor below;
    CHECK(type_distribution(below, line.sheet, 1, Normal));
    CHECK(below.text() == "Y~N()");
    line.editor.select_all();
    CHECK(type_distribution(line.editor, line.sheet, 0, Binomial));
    CHECK(line.editor.text() == "X~B()");

    // A full line stays as it is.
    const std::string full = std::string(calc::expr::kMaxInputLength - 2, 'a') + "~";
    Editor editor(full);
    CHECK_FALSE(
        type_distribution(editor, Sheet({full}, calc::expr::AngleMode::Radians), 0, Normal));
    CHECK(editor.text() == full);
}

TEST_CASE("Completion: through the C interface") {
    const char* const lines[] = {"radius = 3.7", "2x + ra"};
    CalcSheet* sheet = calc_sheet_create(lines, 2, false, nullptr, 0, nullptr);
    CalcEditor* editor = calc_editor_create(lines[1]);
    calc_editor_set_names(editor, sheet, 1);

    const CalcCompletions found = calc_editor_completions(editor, sheet, 1);
    REQUIRE(found.count == 1);
    CHECK(std::string_view(found.names[0].name) == "radius");
    CHECK(std::string_view(found.names[0].detail) == "3.7");
    CHECK(found.names[0].is_defined);
    CHECK(found.names[0].line == 0);
    CHECK(found.start == 3);
    CHECK_FALSE(calc_editor_complete(editor, 1));
    CHECK(calc_editor_complete(editor, 0));
    CHECK(std::string_view(calc_editor_state(editor).text) == "2x + radius");
    CHECK(calc_editor_completions(editor, sheet, 1).count == 0);

    calc_editor_destroy(editor);
    calc_sheet_destroy(sheet);
}

TEST_CASE("Completion: names that have a key of their own, through the C interface") {
    CalcEditor* editor = calc_editor_create("a");
    CHECK(calc_editor_type_name(editor, "sin("));
    CHECK(std::string_view(calc_editor_state(editor).text) == "a sin()");
    CHECK(calc_editor_type_name(editor, "x"));
    CHECK(std::string_view(calc_editor_state(editor).text) == "a sin(x)");
    calc_editor_destroy(editor);

    const std::string full(calc::expr::kMaxInputLength, '1');
    editor = calc_editor_create(full.c_str());
    CHECK_FALSE(calc_editor_type_name(editor, "sin("));
    CHECK(calc_editor_state(editor).text == full);
    calc_editor_destroy(editor);

    const char* const texts[] = {"X ~ N(0, 1)", ""};
    CalcSheet* sheet = calc_sheet_create(texts, 2, false, nullptr, 0, nullptr);
    editor = calc_editor_create("");
    CHECK(calc_editor_type_distribution(editor, sheet, 1, CalcBinomial));
    CHECK(std::string_view(calc_editor_state(editor).text) == "Y~B()");
    CHECK_FALSE(calc_editor_type_distribution(editor, sheet, 1, CalcBinomial));
    CHECK(std::string_view(calc_editor_state(editor).text) == "Y~B()");
    calc_editor_destroy(editor);
    calc_sheet_destroy(sheet);

    // The names, for the list of functions: each can be typed.
    std::set<std::string_view> names;
    for (std::size_t i = 0; i < calc_known_name_count(); ++i) {
        const CalcKnownName name = calc_known_name(i);
        CAPTURE(name.typed);
        CHECK_FALSE(std::string_view(name.detail).empty());
        CHECK(names.insert(name.typed).second);
        if (!name.takes_parentheses) continue;
        editor = calc_editor_create("");
        CHECK(calc_editor_type_name(editor, (std::string(name.typed) + "(").c_str()));
        const std::string_view text = calc_editor_state(editor).text;
        // real(z) and imag(z) are written as re(z) and im(z).
        const std::string_view typed = name.typed;
        const bool is_part = typed == "real" || typed == "imag";
        CHECK(text.starts_with(is_part ? typed.substr(0, 2) : typed));
        CHECK((text.ends_with("()") || text.ends_with("(,)")));  // nCr has two numbers
        calc_editor_destroy(editor);
    }
    CHECK(names.contains("nCr"));
    // The keypad has X ~ N( ) and P( ) for the same. By hand, they are typed and offered as ever.
    CHECK_FALSE(names.contains("normalcdf"));
    CHECK(first_typed("normalc") == "normalcdf()|");
}

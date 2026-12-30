// Tests for how results are shown: format_for_display in every display mode
// (docs/01-requirements.md, section 3.1; step 10 of docs/05-development-plan.md).

#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <cfloat>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <numbers>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "calc/expr/display.hpp"
#include "seed.hpp"

using namespace calc::expr;

namespace {

constexpr DisplayMode kNormalFloat{};
constexpr DisplayMode kSciFloat{.notation = Notation::Scientific};
constexpr DisplayMode kEngFloat{.notation = Notation::Engineering};

// FIX n in the given notation.
DisplayMode fix(int n, Notation notation = Notation::Normal) {
    return {.notation = notation, .fix = n};
}

// The shortest decimal that reads back as `magnitude` (> 0), in scientific format, such as
// "1.2345678e+04": the text that format_exact writes, in another layout.
std::string shortest_scientific(double magnitude) {
    char buffer[32];
    const std::to_chars_result written =
        std::to_chars(buffer, buffer + sizeof buffer, magnitude, std::chars_format::scientific);
    if (written.ec != std::errc{}) return "";  // not reached for a 32-byte buffer
    return std::string(buffer, written.ptr);
}

// The significant digits of that decimal: "12345678" for 12345.678.
std::string shortest_digits(double magnitude) {
    const std::string text = shortest_scientific(magnitude);
    std::string digits;
    for (const char c : text.substr(0, text.find('e'))) {
        if (c != '.') digits += c;
    }
    return digits;
}

// "1.5e+20" -> "1.5e20", "1e-05" -> "1e-5": how exponents were tidied before step 10.
std::string tidy_exponent(const std::string& text) {
    const std::size_t e = text.find('e');
    if (e == std::string::npos) return text;
    std::string tidy = text.substr(0, e + 1);
    std::size_t pos = e + 1;
    if (text[pos] == '-') tidy += '-';
    if (text[pos] == '+' || text[pos] == '-') ++pos;
    while (pos + 1 < text.size() && text[pos] == '0') ++pos;
    return tidy + text.substr(pos);
}

// How NORMAL FLOAT, the only display before step 10, worked then: printf's %.10g, which
// rounds the exact binary value of the double, and an exact tie to even.
std::string before_step_10(double value) {
    if (value == 0) return "0";
    return tidy_exponent(std::format("{:.10g}", value));
}

// SCI FLOAT in the same way: %.9e, without the zeros at the end of the mantissa.
std::string scientific_by_printf(double value) {
    const std::string text = std::format("{:.9e}", value);
    std::string mantissa = text.substr(0, text.find('e'));
    while (mantissa.back() == '0') mantissa.pop_back();
    if (mantissa.back() == '.') mantissa.pop_back();
    return tidy_exponent(mantissa + text.substr(text.find('e')));
}

// True if rounding the shortest decimal half up (A1) and rounding the exact binary value can
// give different digits when `count` digits are kept: the shortest decimal has exactly one
// more digit, and it is a 5 (the exact value may be just below, just above or exactly on the
// half); or the double is subnormal, so its shortest decimal can be much shorter than its
// exact value. Otherwise the two agree: see docs/04-first-loop.md, section 4.16.
bool rounding_may_differ(double value, std::size_t count) {
    if (std::fabs(value) < DBL_MIN) return true;
    const std::string digits = shortest_digits(std::fabs(value));
    return digits.size() == count + 1 && digits.back() == '5';
}

}  // namespace

TEST_CASE("Display format") {
    CHECK(format_for_display(7) == "7");
    CHECK(format_for_display(11.5) == "11.5");
    CHECK(format_for_display(-2.5) == "-2.5");
    CHECK(format_for_display(-0.0) == "0");
    CHECK(format_for_display(0.1 + 0.2) == "0.3");
    CHECK(format_for_display(1.0 / 3) == "0.3333333333");
    CHECK(format_for_display(1234567890) == "1234567890");
    CHECK(format_for_display(12345678901) == "1.23456789e10");
    CHECK(format_for_display(1e20) == "1e20");
    CHECK(format_for_display(1.5e-7) == "1.5e-7");
    CHECK(format_for_display(0.0001) == "0.0001");
    CHECK(format_for_display(0.00001) == "1e-5");
    CHECK(format_for_display(DBL_MAX) == "1.797693135e308");
}

TEST_CASE("Display modes: values in every mode (step 10)") {
    struct Row {
        double value;
        std::string_view normal, sci, eng, normal_fix2, normal_fix0, sci_fix2, eng_fix2,
            normal_fix9;
    };
    const Row rows[] = {
        // The number that :mode uses as its example, and U10.1.
        {12345.678, "12345.678", "1.2345678e4", "12.345678e3", "12345.68", "12346", "1.23e4",
         "12.35e3", "12345.67800"},
        {1234.5678, "1234.5678", "1.2345678e3", "1.2345678e3", "1234.57", "1235", "1.23e3",
         "1.23e3", "1234.567800"},
        {12345, "12345", "1.2345e4", "12.345e3", "12345.00", "12345", "1.23e4", "12.35e3",
         "12345.00000"},
        {1.0 / 3, "0.3333333333", "3.333333333e-1", "333.3333333e-3", "0.33", "0", "3.33e-1",
         "333.33e-3", "0.333333333"},
        {2.0 / 3, "0.6666666667", "6.666666667e-1", "666.6666667e-3", "0.67", "1", "6.67e-1",
         "666.67e-3", "0.666666667"},
        // Half away from zero, on the shortest decimal (A1).
        {2.5, "2.5", "2.5e0", "2.5e0", "2.50", "3", "2.50e0", "2.50e0", "2.500000000"},
        {-2.5, "-2.5", "-2.5e0", "-2.5e0", "-2.50", "-3", "-2.50e0", "-2.50e0", "-2.500000000"},
        {0.125, "0.125", "1.25e-1", "125e-3", "0.13", "0", "1.25e-1", "125.00e-3", "0.125000000"},
        {1.005, "1.005", "1.005e0", "1.005e0", "1.01", "1", "1.01e0", "1.01e0", "1.005000000"},
        {2.675, "2.675", "2.675e0", "2.675e0", "2.68", "3", "2.68e0", "2.68e0", "2.675000000"},
        // Zero, and a negative number that rounds to zero, have no sign.
        {0, "0", "0", "0", "0.00", "0", "0.00", "0.00", "0.000000000"},
        {-0.001, "-0.001", "-1e-3", "-1e-3", "0.00", "0", "-1.00e-3", "-1.00e-3", "-0.001000000"},
        // Small numbers: NORMAL keeps the usual way down to 0.0001.
        {0.0002, "0.0002", "2e-4", "200e-6", "0.00", "0", "2.00e-4", "200.00e-6", "0.000200000"},
        {0.00002, "2e-5", "2e-5", "20e-6", "2.00e-5", "2e-5", "2.00e-5", "20.00e-6",
         "2.000000000e-5"},
        {0.5, "0.5", "5e-1", "500e-3", "0.50", "1", "5.00e-1", "500.00e-3", "0.500000000"},
        // Rounding up adds a digit, or reaches the next power of ten.
        {99.996, "99.996", "9.9996e1", "99.996e0", "100.00", "100", "1.00e2", "100.00e0",
         "99.99600000"},
        {999.6, "999.6", "9.996e2", "999.6e0", "999.60", "1000", "1.00e3", "999.60e0",
         "999.6000000"},
        // At most 10 significant digits.
        {123456789.123, "123456789.1", "1.234567891e8", "123.4567891e6", "123456789.1", "123456789",
         "1.23e8", "123.46e6", "123456789.1"},
        {1234567890.5, "1234567891", "1.234567891e9", "1.234567891e9", "1234567891", "1234567891",
         "1.23e9", "1.23e9", "1234567891"},
        {0.1 * 3 * 1e8, "30000000", "3e7", "30e6", "30000000.00", "30000000", "3.00e7", "30.00e6",
         "30000000.00"},  // 30000000.000000004 in the double
        {0.00012345, "0.00012345", "1.2345e-4", "123.45e-6", "0.00", "0", "1.23e-4", "123.45e-6",
         "0.000123450"},
        // The ends of the range of doubles.
        {DBL_MAX, "1.797693135e308", "1.797693135e308", "179.7693135e306", "1.80e308", "2e308",
         "1.80e308", "179.77e306", "1.797693135e308"},
        {std::numbers::pi, "3.141592654", "3.141592654e0", "3.141592654e0", "3.14", "3", "3.14e0",
         "3.14e0", "3.141592654"},
        {9999999999.6, "1e10", "1e10", "10e9", "1.00e10", "1e10", "1.00e10", "10.00e9",
         "1.000000000e10"},
    };
    for (const Row& row : rows) {
        INFO("value: " << std::format("{}", row.value));
        CHECK(format_for_display(row.value, kNormalFloat) == row.normal);
        CHECK(format_for_display(row.value, kSciFloat) == row.sci);
        CHECK(format_for_display(row.value, kEngFloat) == row.eng);
        CHECK(format_for_display(row.value, fix(2)) == row.normal_fix2);
        CHECK(format_for_display(row.value, fix(0)) == row.normal_fix0);
        CHECK(format_for_display(row.value, fix(2, Notation::Scientific)) == row.sci_fix2);
        CHECK(format_for_display(row.value, fix(2, Notation::Engineering)) == row.eng_fix2);
        CHECK(format_for_display(row.value, fix(9)) == row.normal_fix9);
    }
}

TEST_CASE("Display: rounding is half away from zero, on the shortest decimal (A1)") {
    // An exact half rounds away from zero, not to the even digit as printf does.
    CHECK(format_for_display(0.5, fix(0)) == "1");
    CHECK(format_for_display(1.5, fix(0)) == "2");
    CHECK(format_for_display(2.5, fix(0)) == "3");
    CHECK(format_for_display(-0.5, fix(0)) == "-1");
    CHECK(format_for_display(-2.5, fix(0)) == "-3");
    CHECK(format_for_display(0.375, fix(2)) == "0.38");
    // 0.35, 1.005 and -1.005 are a little below the half in binary, but the decimal that
    // reads back as the same double, which the session file stores, is the half.
    CHECK(format_for_display(0.35, fix(1)) == "0.4");
    CHECK(format_for_display(1.005, fix(2)) == "1.01");
    CHECK(format_for_display(-1.005, fix(2)) == "-1.01");
    // Not a half: 4.35*100 is 434.99999999999994.
    CHECK(format_for_display(4.35 * 100, fix(2)) == "435.00");
    CHECK(format_for_display(4.35 * 100) == "435");
    // In NORMAL FLOAT this changes only numbers whose shortest decimal has an 11th digit, a 5
    // at its end. Before step 10 these were shown as 1234567890 and 123456789.2.
    CHECK(format_for_display(1234567890.5) == "1234567891");
    CHECK(format_for_display(123456789.25) == "123456789.3");
    // And subnormal results (N5): this one was shown as 9.999888672e-321.
    const double subnormal = 1e-300 * 1e-20;
    CHECK(format_for_display(subnormal) == "1e-320");
    CHECK(format_for_display(std::numeric_limits<double>::denorm_min()) == "5e-324");
}

TEST_CASE("Display: rounding up can add a digit (step 10)") {
    CHECK(format_for_display(9.9999999996) == "10");
    CHECK(format_for_display(0.006, fix(2)) == "0.01");
    CHECK(format_for_display(0.005, fix(2)) == "0.01");
    CHECK(format_for_display(0.0049, fix(2)) == "0.00");
    // 10 digits are the limit: the new digit before the point pushes out a decimal.
    CHECK(format_for_display(99999999.996, fix(2)) == "100000000.0");
    CHECK(format_for_display(9.996, fix(2, Notation::Scientific)) == "1.00e1");
    // ENG goes on to the next multiple of 3.
    CHECK(format_for_display(999.6, fix(0, Notation::Engineering)) == "1e3");
    CHECK(format_for_display(999.996, fix(2, Notation::Engineering)) == "1.00e3");
    CHECK(format_for_display(999.99999999995, kEngFloat) == "1e3");
    CHECK(format_for_display(99.999999999995, kEngFloat) == "100e0");
}

TEST_CASE("Display: never more than 10 significant digits (step 10)") {
    CHECK(format_for_display(12345.678, fix(9)) == "12345.67800");
    CHECK(format_for_display(1234567890, fix(9)) == "1234567890");
    CHECK(format_for_display(123456789.5, fix(9)) == "123456789.5");
    CHECK(format_for_display(12345.678, fix(9, Notation::Scientific)) == "1.234567800e4");
    CHECK(format_for_display(123456, fix(9, Notation::Engineering)) == "123.4560000e3");
    CHECK(format_for_display(0.0123456789, fix(9)) == "0.012345679");
    // DisplayMode allows FIX 0 to FIX 9; other numbers are taken as the nearest of those.
    CHECK(format_for_display(12345.678, fix(12)) == "12345.67800");
    CHECK(format_for_display(12345.678, fix(-1)) == "12346");
}

TEST_CASE("Display: where NORMAL changes to scientific notation") {
    // The usual way from 0.0001, after rounding to 10 digits, up to 9999999999.
    CHECK(format_for_display(0.0001) == "0.0001");
    CHECK(format_for_display(0.00009999999999) == "9.999999999e-5");
    CHECK(format_for_display(0.000099999999995) == "0.0001");  // rounds up to 0.0001
    CHECK(format_for_display(9999999999) == "9999999999");
    CHECK(format_for_display(1e10) == "1e10");
    CHECK(format_for_display(-1e10) == "-1e10");
    // FIX n keeps the same limits, and gives the mantissa n digits after the point.
    CHECK(format_for_display(0.0001, fix(2)) == "0.00");
    CHECK(format_for_display(0.00001, fix(2)) == "1.00e-5");
    CHECK(format_for_display(-0.00001, fix(2)) == "-1.00e-5");
    CHECK(format_for_display(9999999999, fix(2)) == "9999999999");
    CHECK(format_for_display(1e10, fix(2)) == "1.00e10");
    CHECK(format_for_display(1e10, fix(0)) == "1e10");
}

TEST_CASE("Display: zero, and numbers that round to zero, have no sign") {
    for (const double zero : {0.0, -0.0}) {
        CHECK(format_for_display(zero) == "0");
        CHECK(format_for_display(zero, kSciFloat) == "0");
        CHECK(format_for_display(zero, kEngFloat) == "0");
        CHECK(format_for_display(zero, fix(2)) == "0.00");
        CHECK(format_for_display(zero, fix(2, Notation::Scientific)) == "0.00");
        CHECK(format_for_display(zero, fix(0, Notation::Engineering)) == "0");
    }
    CHECK(format_for_display(-0.004, fix(2)) == "0.00");
    CHECK(format_for_display(-0.005, fix(2)) == "-0.01");
    CHECK(format_for_display(-0.4, fix(0)) == "0");
    CHECK(format_for_display(-0.5, fix(0)) == "-1");
}

TEST_CASE("Display: ENG exponents are multiples of 3, also below 1") {
    CHECK(format_for_display(1, kEngFloat) == "1e0");
    CHECK(format_for_display(10, kEngFloat) == "10e0");
    CHECK(format_for_display(100, kEngFloat) == "100e0");
    CHECK(format_for_display(1000, kEngFloat) == "1e3");
    CHECK(format_for_display(-123456, kEngFloat) == "-123.456e3");
    CHECK(format_for_display(0.1, kEngFloat) == "100e-3");
    CHECK(format_for_display(0.01, kEngFloat) == "10e-3");
    CHECK(format_for_display(0.001, kEngFloat) == "1e-3");
    CHECK(format_for_display(0.0001, kEngFloat) == "100e-6");
    CHECK(format_for_display(1e-300 * 1e-20, kEngFloat) == "10e-321");
    CHECK(format_for_display(std::numeric_limits<double>::denorm_min(), kEngFloat) == "5e-324");
    CHECK(format_for_display(1e300, kEngFloat) == "1e300");
}

TEST_CASE("Display: FLOAT is the same as printf's rounding, except on a 5 (A1)") {
    // Random doubles, the same every run: any bit pattern (most of them very large or very
    // small), and decimals with up to 13 digits, like the numbers people type. NORMAL FLOAT
    // must look exactly as before step 10, and SCI FLOAT as printf's %.9e, except where A1
    // means to differ: the 11th digit of the shortest decimal is its last and a 5, or the
    // double is subnormal.
    std::mt19937_64 random(test_seed(20261211));
    std::uniform_int_distribution<std::int64_t> mantissa(1, 9'999'999'999'999);
    std::uniform_int_distribution<int> power(-20, 20);
    std::vector<std::string> different;  // the first few differences, for the report
    std::size_t compared = 0;
    for (int i = 0; i < 200'000; ++i) {
        double value = 0;
        if (i % 2 == 0) {
            value = std::bit_cast<double>(random());
            if (!std::isfinite(value)) continue;
        } else {
            value = static_cast<double>(mantissa(random)) * std::pow(10.0, power(random));
            if (i % 4 == 1) value = -value;
        }
        if (value == 0 || rounding_may_differ(value, 10)) continue;
        ++compared;
        for (const auto& [shown, expected] :
             {std::pair{format_for_display(value), before_step_10(value)},
              std::pair{format_for_display(value, kSciFloat), scientific_by_printf(value)}}) {
            if (shown != expected && different.size() < 5) {
                different.push_back(std::format("{}: {} instead of {}", shortest_scientific(value),
                                                shown, expected));
            }
        }
    }
    CHECK(different == std::vector<std::string>{});
    CHECK(compared > 190'000);  // the exceptions are rare
}

TEST_CASE("Display: FIX 2 is the same as printf's %.2f, except on a 5 (A1)") {
    // Numbers from 0.001 to 10 million, which FIX 2 shows the usual way with 2 decimals.
    std::mt19937_64 random(test_seed(20261211));
    std::uniform_real_distribution<double> real(0.01, 1e7);
    std::uniform_int_distribution<std::int64_t> cents(1, 1'000'000'000);  // 0.001 to 1 million
    std::vector<std::string> different;
    std::size_t compared = 0;
    for (int i = 0; i < 100'000; ++i) {
        const double value = i % 2 == 0 ? real(random) : static_cast<double>(cents(random)) / 1000;
        // The digits kept are those before the point and 2 after it: a number whose first
        // digit is at 10^e (e >= -3 here) keeps e+3 digits.
        const std::string text = shortest_scientific(value);
        const int exponent = std::stoi(text.substr(text.find('e') + 1));
        if (rounding_may_differ(value, static_cast<std::size_t>(exponent + 3))) continue;
        ++compared;
        const std::string shown = format_for_display(value, fix(2));
        const std::string expected = std::format("{:.2f}", value);
        if (shown != expected && different.size() < 5) {
            different.push_back(std::format("{}: {} instead of {}", text, shown, expected));
        }
    }
    CHECK(different == std::vector<std::string>{});
    CHECK(compared > 90'000);
}

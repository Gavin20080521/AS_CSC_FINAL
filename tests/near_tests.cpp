// Tests for the values of an expression right next to a place (step 20): they must keep all their
// digits where evaluate() loses them, and otherwise agree with it.

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/derivative.hpp"
#include "calc/sheet/evaluator.hpp"
#include "calc/sheet/near.hpp"
#include "expression_of_x.hpp"

using calc::expr::AngleMode;
using calc::sheet::change_near;
using calc::sheet::evaluate;
using calc::sheet::evaluate_near;
using calc::sheet::evaluate_with_others;
using calc::sheet::has_lost_angle;
using calc::sheet::is_known_near;
using calc::sheet::is_too_small_near;
using calc::sheet::is_zero_at;
using calc::sheet::Place;
using calc::sheet::Prepared;
using calc::sheet::TooSmall;

namespace {

constexpr double kPi = std::numbers::pi;

double relative(double found, double exact) { return std::fabs(found / exact - 1); }

}  // namespace

TEST_CASE("Near: next to a place, a value keeps all its digits") {
    struct Known {
        std::string_view text;
        double place;  // the double next to √2, 1/3 or π, which stands for the number itself
        double distance;
        double value;  // calculated with 90 digits
    };
    const double root2 = std::sqrt(2.0);
    const Known known[] = {
        {"x^2 - 2", root2, 1e-20, 2.82842712474619010e-20},
        {"1/sqrt(x^2 - 2)", root2, 1e-20, 5.94603557501360533e+9},
        {"2 - x^2", -root2, 1e-20, 2.82842712474619010e-20},
        {"3x - 1", 1.0 / 3, 1e-20, 3e-20},
        {"10x - 3", 0.3, -1e-30, -1e-29},
        {"x + 0.1 - 0.4", 0.3, 1e-30, 1e-30},
        {"4x - x^2 - 3", 1, 1e-12, 1.99999999999900000e-12},
        {"x^3 - x", 1, 1e-18, 2e-18},
        {"x^2 - 63.716", std::sqrt(63.716), 1e-20, 1.59644605295637848e-19},
        {"sin(x)", kPi, 1e-20, -1e-20},
        {"sin(x)", 2 * kPi, -1e-20, -1e-20},
        {"cos(x)", kPi / 2, 1e-20, -1e-20},
        {"tan(x)", kPi / 2, -1e-9, 1e9},
        {"1 - cos(x)", 0, 1e-10, 5e-21},
        {"1 - sin(x)", kPi / 2, 1e-7, 4.99999999999999583e-15},
        {"e^x - 1", 0, 1e-20, 1e-20},
        {"e^x - 5", std::log(5.0), 1e-20, 5e-20},
        {"2^x - 8", 3, 1e-20, 5.54517744447956248e-20},
        {"ln(x)", 1, 1e-20, 1e-20},
        {"ln(x^2 - 1)", root2, 1e-20, 2.82842712474619010e-20},
        {"acos(x)", 1, -1e-20, 1.41421356237309505e-10},
        {"x^x - 4", 2, 1e-20, 6.77258872223978124e-20},
        {"3^x - 81", 4, 1e-20, 8.89875953821168781e-19},  // e^(4 ln(3)) is not exactly 81
        {"x^x - 27", 3, 1e-20, 5.66625317940389633e-19},
        {"cbrt(8^x) - 16", 4, 1e-20, 1.10903548889591261e-19},
        {"|x| - 1.7", -1.7, 1e-20, -1e-20},
        {"x^(1/3) + 2", -8, 1e-20, 8.33333333333333333e-22},
        // Next to 0, but not there: both numbers have the same first 14 digits.
        {"x - sin(x)", 1e-7, 1e-9, 1.71716833333333222986e-22},
        {"e^x - 1 - x", 1e-6, 1e-8, 5.10050171716876646349e-13},
        // Where a factor of 48, or a large x, makes the last digit of the place matter
        {"sin(48x)", 9.43, 1e-9, 2.48041383247370330167e-1},
        {"sin(x)^2", 1e9, 0.3, 5.91479059086802631603e-1},
    };
    for (const Known& example : known) {
        INFO(example.text << " at " << example.place);
        const double value = evaluate_near(expression_of_x(example.text), AngleMode::Radians,
                                           example.place, example.distance);
        CHECK(relative(value, example.value) < 2e-15);
    }
    // In degrees, and in a function with another x
    CHECK(relative(evaluate_near(expression_of_x("sin(x)"), AngleMode::Degrees, 180, 1e-20),
                   -1e-20 * kPi / 180) < 2e-15);
    CHECK(relative(evaluate_near(expression_of_x("f(2x) - 2", "x^2"), AngleMode::Radians, root2 / 2,
                                 1e-20),
                   4 * root2 * 1e-20) < 2e-15);
    // A small difference that is not rounding stays: 1/(x - 2 + 10^-10) has no pole at 2.
    CHECK(relative(evaluate_near(expression_of_x("x - 2 + 10^-10"), AngleMode::Radians, 2, 1e-20),
                   1e-10) < 1e-9);
    // Far from 0, x itself has few digits; sin(10^15) is not 0 up to rounding.
    CHECK(std::fabs(evaluate_near(expression_of_x("sin(x)"), AngleMode::Radians, 1e15, 0.5) -
                    std::sin(1e15 + 0.5)) < 1e-12);
}

// Every rule of near.cpp, checked in two ways that do not use it: the change at a tiny distance is
// the derivative times the distance, and farther away it is the difference of two values.
TEST_CASE("Near: the change agrees with the derivative and with other values") {
    struct Example {
        std::string_view text;
        std::vector<double> places;
    };
    const Example examples[] = {
        {"x + 3", {-2, 0, 0.7}},
        {"2 - 3x", {-2, 0, 0.7}},
        {"x (x - 1.3)", {-2, 0, 0.7, 1.3}},
        {"(x + 1)/(x - 5)", {-2, 0, 0.7}},
        {"1/x", {-2, 0.7}},
        {"x^2", {-2, 0.7}},
        {"x^5", {-2, 0.7}},
        {"x^-3", {-2, 0.7}},
        {"x^1.7", {0.7, 3}},
        {"x^(1/3)", {-2, 0.7}},
        {"x^(2/3)", {-2, 0.7}},
        {"x^(-2/3)", {-2, 0.7}},
        {"sqrt(x)", {0.7, 3}},
        {"cbrt(x)", {-2, 0.7}},
        {"root(x, 4)", {0.7, 3}},
        {"root(x, 5)", {-2, 0.7}},
        {"|x|", {-2, 0.7}},
        {"e^x", {-2, 0, 0.7}},
        {"exp(-x^2)", {-2, 0.7}},
        {"2^x", {-2, 0, 0.7}},
        {"x^x", {0.7, 3}},
        {"ln(x)", {0.7, 1, 3}},
        {"log(x)", {0.7, 1, 3}},
        {"sin(x)", {-2, 0, 0.7, kPi}},
        {"cos(x)", {-2, 0.7, kPi / 2}},
        {"tan(x)", {-2, 0, 0.7, kPi}},
        {"asin(x)", {-0.9, 0, 0.7}},
        {"acos(x)", {-0.9, 0, 0.7}},
        {"atan(x)", {-2, 0, 0.7}},
        {"f(x^2 + 1)", {-2, 0.7}},  // f(x) = sin(x)/x
    };
    for (const AngleMode mode : {AngleMode::Radians, AngleMode::Degrees}) {
        for (const Example& example : examples) {
            const Prepared f = expression_of_x(example.text, "sin(x)/x");
            const Prepared slope =
                calc::sheet::measure(*calc::sheet::derivative(f.expression, mode));
            for (const double place : example.places) {
                INFO(example.text << " at " << place
                                  << (mode == AngleMode::Degrees ? " in degrees" : ""));
                const double there = evaluate(f, mode, place).value();
                const double rises = evaluate(slope, mode, place).value();
                for (const double tiny : {1e-150, -1e-150}) {
                    CHECK(std::fabs(change_near(f, mode, place, tiny) / tiny - rises) <=
                          1e-14 * std::max(1.0, std::fabs(rises)));
                }
                for (const double distance : {0.05, -0.05, 0.21, 1.1, -0.6, 2.9, -3.7, 40.0}) {
                    const auto value = evaluate(f, mode, place + distance);
                    const double near = evaluate_near(f, mode, place, distance);
                    INFO("at a distance of " << distance);
                    REQUIRE(std::isnan(near) == !value.has_value());
                    if (!value) continue;
                    const double size = std::max({1.0, std::fabs(there), std::fabs(*value)});
                    // 43^43 is e^162, whose last digits are those of 162.
                    CHECK(std::fabs(near - *value) <= 1e-13 * size);
                    CHECK(std::fabs(change_near(f, mode, place, distance) - (*value - there)) <=
                          1e-13 * size);
                }
            }
        }
    }
}

TEST_CASE("Near: far from the place, a value has its own digits") {
    // e^x is 1 at 0 and changes by almost -1 from there: the small rest must not be lost.
    struct Known {
        std::string_view text;
        double distance;
        double value;  // calculated with 60 digits
    };
    const Known known[] = {
        {"e^(-x)", 80, 1.80485138784541517e-35},
        {"0.1 e^(-x/83)", 2950, 3.66633605485015190e-17},
        {"x^2 e^(-x)", 100, 3.72007597602083596e-40},
        {"e^(-x) - e^(-2x)", 90, 8.19401262399051534e-40},
        {"(3 + x)^(-7)", 1e9, 9.99999979000000252e-64},
        {"102/(12.5 - x) (1 - x^2)", 2e153, 2.04e155},
        // Functions of a number that is much larger at the place
        {"sin(e^(-x))", 80, 1.80485138784541517e-35},
        {"atan(e^(-x))", 80, 1.80485138784541517e-35},
        {"asin(e^(-x))", 80, 1.80485138784541517e-35},
        {"sin(x - 1)", 1 + 0x1p-40, 0x1p-40},
        {"asin(5/x)", 1e40, 5e-40},
        {"asin(5/x) - 5/x", 1e6, 2.08333333335677083e-17},
    };
    for (const Known& example : known) {
        INFO(example.text << " at " << example.distance);
        const Prepared f = expression_of_x(example.text);
        CHECK(relative(evaluate_near(f, AngleMode::Radians, 0, example.distance), example.value) <
              2e-15);
        CHECK(is_known_near(f, AngleMode::Radians, 0, example.distance));
    }
    // The angle is 10^19 and more: any value from -1 to 1, but none outside.
    for (double distance = 1e-17; distance < 1e-14; distance *= 1.7) {
        CHECK(std::fabs(evaluate_near(expression_of_x("cos(250/x)"), AngleMode::Radians, 0,
                                      distance)) <= 1);
    }
}

TEST_CASE("Near: whether a value is more than rounding") {
    const auto known = [](std::string_view text, double place, double distance) {
        return is_known_near(expression_of_x(text), AngleMode::Radians, place, distance);
    };
    CHECK(known("x^2 - 2", std::sqrt(2.0), 1e-20));
    CHECK(known("1 - cos(x)", 0, 1e-10));
    CHECK(known("e^(-x) - 10^-20", 0, 46));
    CHECK(known("0.1 e^(-x/83) - 4*10^-17", 0, 2950));
    CHECK(known("x - x + 10^-300", 0, 5));
    CHECK(known("sqrt(2)^2 - 2 + x", 0, 1e-20));
    CHECK(known("sqrt(ln(x/x)) + x", 0, 0.7));  // though x/x can seem to be less than 1
    // The exponent is 0 there, though 0.00028 times 6.25·10^18 can be 0.4 off with 16 digits.
    for (double distance = 1e-4; distance > 1e-8; distance /= 1.3) {
        CHECK(known("e^(700000x - 0.00028x^2) - 0.5", 2.5e9, distance));
        CHECK(known("e^(300000x - 0.00012x^2) - 0.5", 2.5e9, distance));
    }
    CHECK_FALSE(known("x - x", 1, 0.1));   // it is 0
    CHECK_FALSE(known("sqrt(x)", 1, -2));  // there is none
    CHECK_FALSE(known("sin(x)^2 + cos(x)^2 - 1", 1, 0.1));
    CHECK_FALSE(known("1 - e^(-x) - 1 + 10^-40", 0, 100));
    // The solution of ln(x + 1) - ln(x) = 10^-8 is next to 10^8.
    CHECK(known("ln(x + 1) - ln(x) - 10^-8", 0, 9e7));
    CHECK_FALSE(known("ln(x + 1) - ln(x) - 10^-8", 0, 99999999.5));
    CHECK(known("cos(x)", 0, 1e40));         // 1e40 is a number like any other,
    CHECK_FALSE(known("cos(3x)", 0, 1e40));  // but 30 digits of 3x say nothing about its cosine
    // Too small for a double: 10^-360 and -10^-400
    CHECK_FALSE(known("x^3", 0, 1e-120));
    CHECK_FALSE(known("(x - 1)^20 (x - 5)", 1, 1e-20));
}

TEST_CASE("Near: at the double itself, or at the number that it stands for") {
    // sin(π) is 0, and the sine of the double next to π is what is left of π.
    const Prepared sine = expression_of_x("sin(x)");
    CHECK(evaluate_near(sine, AngleMode::Radians, kPi, 0) == 0);
    CHECK_FALSE(is_known_near(sine, AngleMode::Radians, kPi, 0));
    CHECK(relative(evaluate_near(sine, AngleMode::Radians, kPi, 0, Place::Itself),
                   1.2246467991473532e-16) < 1e-15);
    CHECK(is_known_near(sine, AngleMode::Radians, kPi, 0, Place::Itself));
    // Of cos(x) - 1 + x^2/2, x^4/24 is left. At 10^-8, that is less than its last digits say.
    const Prepared rest = expression_of_x("cos(x) - 1 + x^2/2");
    CHECK(relative(evaluate_near(rest, AngleMode::Radians, 0.001, 0, Place::Itself),
                   4.16666652777778060e-14) < 1e-6);
    CHECK(is_known_near(rest, AngleMode::Radians, 0.001, 0, Place::Itself));
    CHECK_FALSE(is_known_near(rest, AngleMode::Radians, 1e-8, 0, Place::Itself));
}

TEST_CASE("Near: asin and acos up to 1, and 90 degrees") {
    const Prepared acos = expression_of_x("acos(x/x)");
    const Prepared asin = expression_of_x("asin(x/x) - 90");
    for (const double distance : {1e-5, 0.7, 5.0, -300.0}) {
        INFO("at " << distance);
        CHECK(evaluate_near(acos, AngleMode::Radians, 0, distance) == 0);
        CHECK(evaluate_near(acos, AngleMode::Degrees, 0, distance) == 0);
        CHECK(std::fabs(evaluate_near(asin, AngleMode::Degrees, 0, distance)) < 1e-28);
        CHECK(is_known_near(expression_of_x("asin(x/x)"), AngleMode::Radians, 0, distance));
    }
    // Exactly 0 at the place, although 90 is π/2 times 180/π there
    CHECK(evaluate_near(expression_of_x("acos(sin(x)) - x/2"), AngleMode::Degrees, 180, 0) == 0);
    CHECK(relative(evaluate_near(expression_of_x("acos(1 - x)"), AngleMode::Radians, 0, 1e-20),
                   1.41421356237309505e-10) < 1e-15);
}

TEST_CASE("Near: a part that is too small for a double") {
    const auto too_small = [](std::string_view text, double place, double distance) {
        return is_too_small_near(expression_of_x(text), AngleMode::Radians, place, distance);
    };
    CHECK(too_small("1 + e^(-x)", 1000, 1));
    CHECK(too_small("1/x^x", -1000, 0));
    CHECK_FALSE(too_small("e^(-x)", 0, 600));
    CHECK_FALSE(too_small("x - x", 1000, 1));  // 0
    CHECK_FALSE(too_small("sin(x)^2 + cos(x)^2 - 1", 1, 0.1));

    // What depends on it is something else with other numbers in its place.
    const auto with_others = [](std::string_view text, double place, double distance,
                                std::uint32_t seed) {
        return evaluate_with_others(expression_of_x(text), AngleMode::Radians, place, distance,
                                    seed);
    };
    for (const std::string_view text :
         {"e^(-x)", "e^(-x)/e^(-x - 1)", "ln(e^(-x))", "(e^(-x))^0.01"}) {
        INFO(text);
        for (const double place : {0.0, 1000.0}) {
            const double value = with_others(text, place, 1001 - place, 1);
            CHECK(std::fabs(with_others(text, place, 1001 - place, 2) / value - 1) > 1e-3);
        }
    }
    // Such a part has a sign: 0 would be another number, and √x has no value below it.
    CHECK(evaluate_near(expression_of_x("e^(-e^x)"), AngleMode::Radians, 0, 10) > 0);
    CHECK(evaluate_near(expression_of_x("-e^(-e^x)"), AngleMode::Radians, 0, 10) < 0);
    CHECK(evaluate_near(expression_of_x("sqrt(e^x)"), AngleMode::Radians, 0, -1000) > 0);
    // For an integral, it is 0: e^(-x) is not 10^-324, but 10^(-4·10^26).
    const Prepared gamma = expression_of_x("x^10 e^(-x)");
    CHECK(evaluate_near(gamma, AngleMode::Radians, 0, 1e27) > 1e-60);
    CHECK(evaluate_near(gamma, AngleMode::Radians, 0, 1e27, Place::Meant, TooSmall::Zero) == 0);
    CHECK(with_others("1 - e^(-x)", 0, 1000, 1) == 1);
    CHECK(with_others("e^(-x) (x - x)", 0, 1000, 1) == 0);
    CHECK(with_others("e^(-x) (x - 740)", 0, 739, 1) < 0);
    CHECK(with_others("e^(-x) (x - 740)", 0, 741, 1) > 0);
}

TEST_CASE("Near: whether a value is 0 at a double") {
    const auto zero = [](std::string_view text, double x) {
        return is_zero_at(expression_of_x(text), AngleMode::Radians, x);
    };
    for (const std::string_view text :
         {"sin(x)^2 + cos(x)^2 - 1", "sin(x) - cos(x - pi/2)", "ln(x^2) - 2ln(x)", "x - x",
          "x^x - e^(x ln(x))", "2^x - e^(x ln(2))", "sqrt(x)^2 - x"}) {
        for (const double x : {0.3819, 5.317, 47.11}) {
            INFO(text << " at " << x);
            CHECK(zero(text, x) == true);
        }
    }
    CHECK(zero("1 + 10^-25 x - 1", 0.3819) == false);
    CHECK(zero("2 - x^2", 1.4142135623730951) == false);  // -2.7·10^-16
    CHECK(zero("sin(x)", kPi) == false);
    CHECK(zero("e^(-x)", 700) == false);
    CHECK_FALSE(zero("sqrt(-x)", 1).has_value());
    CHECK_FALSE(zero("ln(e^x) - x", -1000).has_value());  // e^x is too small for a double
    // asin(ln(0.6)) is negative, and has a power of 0 but none of a number next to it.
    CHECK_FALSE(zero("asin(ln(x))^(acos(x/x)) - |x|", 0.6).has_value());
}

TEST_CASE("Near: large angles") {
    // The double next to -218042·2π: it stands for that number, where sin(x) is 0 and cos(x) is 1.
    constexpr double kTurns = -1369998.2907480516;
    CHECK(evaluate_near(expression_of_x("sin(x)"), AngleMode::Radians, kTurns, 0) == 0);
    for (const double distance : {1e-9, -1e-9}) {
        CHECK(relative(evaluate_near(expression_of_x("ln(cbrt(cos(x)))"), AngleMode::Radians,
                                     kTurns, distance),
                       -1e-18 / 6) < 1e-15);
    }
    // 30 digits are enough for the sine of 10^28, but not for that of 10^30.
    const Prepared f = expression_of_x("sin(x^2)");
    CHECK_FALSE(has_lost_angle(f, AngleMode::Radians, 0, 1e14));
    CHECK(has_lost_angle(f, AngleMode::Radians, 0, 1e15));
}

TEST_CASE("Near: a power too small or too large for a double at the place, but not elsewhere") {
    const auto value = [](std::string_view text, double place, double x) {
        return evaluate_near(expression_of_x(text), AngleMode::Radians, place, x - place);
    };
    CHECK(relative(value("2^(-x)", 2000, 1000), 0x1p-1000) < 1e-15);
    CHECK(relative(value("x^2/2^x", 2000, 1000), 1e6 * 0x1p-1000) < 1e-15);
    CHECK(relative(value("0.02^(2x)", 1000, 5), 1.024e-17) < 1e-14);
    CHECK(relative(value("x^(-50)", 1e10, 10), 1e-50) < 1e-14);
    CHECK(relative(value("e^x", 2000, 2), 7.38905609893065023) < 1e-15);
    // Where e^-740 has only one digit
    CHECK(relative(value("e^(-x)", 740, 100), 3.72007597602083596e-44) < 1e-14);
    CHECK(relative(value("0.3^x", 615, 20), 3.486784401e-11) < 1e-14);
    // x^(1.5/(4x)) is 1 up to 16 digits, but not its power of -x: that is x^(-0.375). And this
    // power of 1 + 10^-17 is e^(-10^17).
    CHECK(relative(value("((x^(1/4))^(1.5/x))^(-x)", 0, 1e16), 1e-6) < 1e-14);
    CHECK(value("(1 + x)^(-1/x^2)", 0, 1e-17) == std::numeric_limits<double>::denorm_min());
}

TEST_CASE("Near: a power that is whole with 16 digits is whole") {
    const auto value = [](std::string_view text, double place, double distance) {
        return evaluate_near(expression_of_x(text), AngleMode::Radians, place, distance);
    };
    CHECK(value("(x - 1)^log(1000)", 0, 0.5) == -0.125);
    CHECK(relative(value("(x - 3)^(1.5/0.003)", 0, 2), 1) < 1e-15);
    CHECK(is_known_near(expression_of_x("(x - 2)^(1.5/0.003)"), AngleMode::Radians, 0, 0.99));
    CHECK(std::isnan(value("(x - 1)^log(1001)", 0, 0.5)));
}

TEST_CASE("Near: a pole and a hole have values next to them, but no change") {
    const auto value = [](std::string_view text, double place, double distance) {
        return evaluate_near(expression_of_x(text), AngleMode::Radians, place, distance);
    };
    const auto change = [](std::string_view text, double place, double distance) {
        return change_near(expression_of_x(text), AngleMode::Radians, place, distance);
    };
    CHECK(value("1/(x - 3)", 3, 1e-100) == 1e100);
    CHECK(std::isnan(change("1/(x - 3)", 3, 1e-100)));
    CHECK(value("sin(x)/x", 0, 1e-100) == 1);
    CHECK(std::isnan(change("sin(x)/x", 0, 1e-100)));
    CHECK(value("x ln(x)", 0, 1e-100) == 1e-100 * std::log(1e-100));
    CHECK(std::fabs(value("atan(1/x)", 0, 1e-100) - kPi / 2) < 1e-15);
    CHECK(std::fabs(value("sin(1/x)", 0, 0.01) - std::sin(100.0)) < 1e-14);
    // Where there is no value, on one side or on both
    CHECK(std::isnan(value("sqrt(x - 2)", 2, -1e-100)));
    CHECK(value("sqrt(x - 2)", 2, 1e-100) == 1e-50);
    CHECK(std::isnan(value("asin(x)", 1, 1e-100)));
    CHECK(std::isnan(value("ln(-x^2)", 0, 1)));
    CHECK(std::isnan(value("x^0.5", -3, 1)));
    CHECK(std::isnan(value("e^x", 0, 1000)));  // too large for a double
}

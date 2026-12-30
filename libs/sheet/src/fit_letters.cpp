#include "fit_letters.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <numbers>
#include <utility>

#include "calc/sheet/formula.hpp"
#include "calc/sheet/special.hpp"
#include "calc/stats/fit.hpp"
#include "names.hpp"
#include "root_exponent.hpp"
#include "table_maker.hpp"

namespace calc::sheet {
namespace {

using expr::Builtin;
using stats::Operation;

constexpr double kNone = std::numeric_limits<double>::quiet_NaN();
constexpr std::size_t kMostSteps = 300;  // of a model
constexpr const char* kNoBest = "no best fit";

// ---- What is in the formula ----

// Whether a part of the formula changes from row to row, and whether it has letters to look for.
struct Contents {
    bool cells = false;
    bool letters = false;
    bool constant() const { return !cells && !letters; }
};

class Contained {
  public:
    explicit Contained(std::size_t columns) : columns_(columns) {}

    // In the expression of a function, `cells` says whether the part has the x of the function.
    Contents in(const Expression& e) {
        const auto known = found_.find(&e);
        if (known != found_.end()) return known->second;
        Contents found;
        if (e.kind == Kind::Parameter) {
            found.cells = true;
        } else if (e.kind == Kind::Column) {
            (is_letter(e) ? found.letters : found.cells) = true;
        }
        // The function of a call has an x of its own, and no letters.
        const std::size_t count = e.kind == Kind::Call ? 1 : e.parts.size();
        for (std::size_t k = 0; k < count; ++k) {
            const Contents part = in(*e.parts[k]);
            found.cells = found.cells || part.cells;
            found.letters = found.letters || part.letters;
        }
        found_.emplace(&e, found);
        return found;
    }

    bool is_letter(const Expression& e) const {
        return e.kind == Kind::Column && column_of(e) >= columns_;
    }
    std::size_t letter_of(const Expression& e) const { return column_of(e) - columns_; }
    // The place of a column in the table.
    static std::size_t column_of(const Expression& e) {
        return e.kind == Kind::Parameter ? 0 : static_cast<std::size_t>(e.value);
    }

    // The columns that the expression uses, and how often each letter is there.
    void count(const Expression& e, std::vector<bool>& columns, std::vector<int>& letters) const {
        if (is_letter(e)) {
            ++letters[letter_of(e)];
        } else if (e.kind == Kind::Column || e.kind == Kind::Parameter) {
            columns[column_of(e)] = true;
        }
        const std::size_t parts = e.kind == Kind::Call ? 1 : e.parts.size();
        for (std::size_t k = 0; k < parts; ++k) count(*e.parts[k], columns, letters);
    }

  private:
    std::size_t columns_;
    std::map<const Expression*, Contents> found_;
};

// ---- a b^x, a e^(k x) and a x^n ----

// A formula as a product, if its logarithm is a straight line: ln(a b^x) is ln a + x ln b.
struct Product {
    struct Factor {
        ExpressionPtr expression{};
        bool below = false;  // it is under a fraction bar
    };
    std::vector<Factor> constants{};  // the same in every row: a
    // What changes from row to row: b^x. The base is null for e^(k x).
    ExpressionPtr base{};
    ExpressionPtr exponent{};
    bool below = false;
    bool negative = false;  // there is a − before it
};

class ProductFinder {
  public:
    explicit ProductFinder(Contained& contained) : contained_(contained) {}

    std::optional<Product> find(const ExpressionPtr& e) {
        if (!add(e, false) || !product_.exponent) return std::nullopt;
        return std::move(product_);
    }

  private:
    // Returns false if the formula is no such product.
    bool add(const ExpressionPtr& e, bool below) {
        const Contents contents = contained_.in(*e);
        switch (e->kind) {
            case Kind::Negate:
                product_.negative = !product_.negative;
                return add(e->parts[0], below);
            case Kind::Multiply:
                return add(e->parts[0], below) && add(e->parts[1], below);
            case Kind::Divide:
                if (contents.constant()) break;  // 1/2
                return add(e->parts[0], below) && add(e->parts[1], !below);
            default:
                break;
        }
        if (!contents.cells) {
            product_.constants.push_back({e, below});
            return true;
        }
        // a x e^(-k x) has two factors with an x, and a 2^x is a line with a number less.
        if (product_.exponent || !contents.letters) return false;
        const bool power = e->kind == Kind::Power;
        if (!power && !(e->kind == Kind::Builtin && e->builtin->id == Builtin::Exp)) return false;
        product_.base = power && !is_e(*e->parts[0]) ? e->parts[0] : nullptr;
        product_.exponent = e->parts[power ? 1 : 0];
        product_.below = below;
        const Contents above = contained_.in(*product_.exponent);
        if (above.cells) {  // b^x
            return (!product_.base || !contained_.in(*product_.base).cells) &&
                   is_straight(*product_.exponent);
        }
        return product_.base && !contained_.in(*product_.base).letters;  // x^n
    }

    static bool is_e(const Expression& e) {
        return e.kind == Kind::Constant && e.builtin->id == Builtin::E;
    }

    // Whether an exponent is K u + C, where K and C are the same in every row and u has no letters:
    // k x, a + b x, -t/T, -E/(R T), (x - m)/s. Not -k x^2: that is a bell curve, and nobody fits
    // one by its logarithms, which would only look at its ends.
    bool is_straight(const Expression& e) {
        const Contents contents = contained_.in(e);
        if (!contents.cells) return true;
        if (!contents.letters) return !has_even_power(e);
        switch (e.kind) {
            case Kind::Negate:
                return is_straight(*e.parts[0]);
            case Kind::Add:
            case Kind::Subtract:
                return is_straight(*e.parts[0]) && is_straight(*e.parts[1]);
            case Kind::Multiply: {
                const bool first = contained_.in(*e.parts[0]).cells;
                const bool second = contained_.in(*e.parts[1]).cells;
                return !(first && second) && is_straight(*e.parts[0]) && is_straight(*e.parts[1]);
            }
            case Kind::Divide:
                if (contained_.in(*e.parts[1]).cells) {
                    return !contained_.in(*e.parts[0]).cells && is_product(*e.parts[1]);
                }
                return is_straight(*e.parts[0]);
            default:
                return false;
        }
    }

    // Whether 1 over it is K u: R T is a product of something with letters and something with
    // cells.
    bool is_product(const Expression& e) {
        const Contents contents = contained_.in(e);
        if (!contents.cells) return true;
        if (!contents.letters) return !has_even_power(e);
        return (e.kind == Kind::Multiply || e.kind == Kind::Divide) && is_product(*e.parts[0]) &&
               is_product(*e.parts[1]);
    }

    bool has_even_power(const Expression& e) {
        if (e.kind == Kind::Power && e.parts[1]->kind == Kind::Number &&
            std::fmod(e.parts[1]->value, 2) == 0 && contained_.in(*e.parts[0]).cells) {
            return true;
        }
        const std::size_t count = e.kind == Kind::Call ? 1 : e.parts.size();
        for (std::size_t k = 0; k < count; ++k) {
            if (has_even_power(*e.parts[k])) return true;
        }
        return false;
    }

    Contained& contained_;
    Product product_;
};

// ---- The r of a straight line ----

// c + p·(one letter) + q·(another one)
struct Affine {
    double constant = 0;
    std::vector<double> letters{};

    bool is_number() const {
        return std::ranges::all_of(letters, [](double factor) { return factor == 0; });
    }
};
Affine plus(const Affine& a, const Affine& b, double sign) {
    Affine sum = a;
    sum.constant += sign * b.constant;
    for (std::size_t k = 0; k < sum.letters.size(); ++k) sum.letters[k] += sign * b.letters[k];
    return sum;
}
std::optional<Affine> times(const Affine& a, const Affine& b) {
    if (!a.is_number() && !b.is_number()) return std::nullopt;
    const Affine& with_letters = a.is_number() ? b : a;
    const double factor = a.is_number() ? a.constant : b.constant;
    Affine product = with_letters;
    product.constant *= factor;
    for (double& letter : product.letters) letter *= factor;
    return product;
}

// at_zero + slope · x, where x is a column
struct Straight {
    Affine at_zero{};
    Affine slope{};
};

class StraightFinder {
  public:
    StraightFinder(Contained& contained, std::size_t letters, expr::AngleMode angle_mode)
        : contained_(contained), letters_(letters), angle_mode_(angle_mode) {}

    // The formula as a straight line in the only column that it uses, or nothing.
    std::optional<Straight> find(const ExpressionPtr& e) {
        const Contents contents = contained_.in(*e);
        Straight line{.at_zero = number(0), .slope = number(0)};
        if (contents.constant()) {
            line.at_zero.constant = evaluate(measure(e), angle_mode_).value_or(kNone);
            return line;
        }
        switch (e->kind) {
            case Kind::Parameter:
            case Kind::Column:
                if (contents.letters) {
                    line.at_zero.letters[contained_.letter_of(*e)] = 1;
                } else {
                    line.slope.constant = 1;
                }
                return line;
            case Kind::Negate: {
                const auto inside = find(e->parts[0]);
                if (!inside) return std::nullopt;
                return Straight{plus(number(0), inside->at_zero, -1),
                                plus(number(0), inside->slope, -1)};
            }
            case Kind::Add:
            case Kind::Subtract:
            case Kind::Multiply:
            case Kind::Divide:
                break;
            default:
                return std::nullopt;
        }
        const auto a = find(e->parts[0]);
        const auto b = a ? find(e->parts[1]) : std::nullopt;
        if (!b) return std::nullopt;
        if (e->kind == Kind::Add || e->kind == Kind::Subtract) {
            const double sign = e->kind == Kind::Add ? 1 : -1;
            return Straight{plus(a->at_zero, b->at_zero, sign), plus(a->slope, b->slope, sign)};
        }
        Straight factor = *b;
        if (e->kind == Kind::Divide) {
            if (!contained_.in(*e->parts[1]).constant()) return std::nullopt;
            factor.at_zero.constant = 1 / factor.at_zero.constant;
        }
        const auto at_zero = times(a->at_zero, factor.at_zero);
        const auto first = times(a->at_zero, factor.slope);
        const auto second = times(a->slope, factor.at_zero);
        const auto square = times(a->slope, factor.slope);
        if (!at_zero || !first || !second || !square || square->constant != 0 ||
            !square->is_number()) {
            return std::nullopt;
        }
        return Straight{*at_zero, plus(*first, *second, 1)};
    }

  private:
    Affine number(double value) const {
        return {.constant = value, .letters = std::vector<double>(letters_, 0)};
    }

    Contained& contained_;
    std::size_t letters_;
    expr::AngleMode angle_mode_;
};

// ---- The answer ----

// The last answers are kept: while somebody types in another line or drags a slider, the sheet is
// calculated again and again, and most of its fits are the same as before.
std::expected<stats::Fit, stats::NoFit> remembered_fit(const stats::Model& model,
                                                       const stats::Samples& samples) {
    struct Known {
        stats::Model model;
        stats::Samples samples;
        std::expected<stats::Fit, stats::NoFit> answer;
    };
    constexpr std::size_t kMost = 40;
    thread_local std::vector<Known> known;  // the last ones at the end
    const auto same = std::ranges::find_if(known, [&](const Known& k) {
        return k.model == model && k.samples.y == samples.y && k.samples.inputs == samples.inputs &&
               k.samples.rounding == samples.rounding;
    });
    if (same != known.end()) {
        std::rotate(same, same + 1, known.end());
        return known.back().answer;
    }
    if (known.size() == kMost) known.erase(known.begin());
    known.push_back({model, samples, stats::fit(model, samples)});
    return known.back().answer;
}

class LetterFinder {
  public:
    explicit LetterFinder(const FitQuestion& question)
        : question_(question),
          contained_(question.columns.size()),
          numbers_(question.columns.size() + question.letters.size(), kNone),
          left_columns_(question.columns.size(), false),
          right_columns_(question.columns.size(), false),
          count_(question.letters.size(), 0),
          ln_(question.letters.size(), 0) {}

    FitAnswer find() {
        contained_.count(*question_.left.expression, left_columns_, count_);
        contained_.count(*question_.right.expression, right_columns_, count_);
        find_rows();
        if (rows_.empty()) {
            unfinished("The table has no numbers for " + listed(names_of_columns(true)) + " yet",
                       "no numbers yet");
            return std::move(answer_);
        }
        find_left();
        make_model();
        if (unusable_ != nullptr) {
            explain_unusable();
            return std::move(answer_);
        }
        if (model_.steps().size() > kMostSteps) {
            answer_.problem.message = "This takes too long to calculate";
            answer_.unsuitable = "takes too long";
            return std::move(answer_);
        }
        const stats::Samples samples = make_samples();
        answer_.points = samples.y.size();
        if (samples.y.empty()) {
            answer_.notes.clear();
            return std::move(answer_);
        }
        const auto found = remembered_fit(model_, samples);
        if (!found) {
            explain(found.error(), samples.y.size());
            return std::move(answer_);
        }
        if (!take_letters(found->unknowns)) return std::move(answer_);
        find_r_squared(found->unexplained);
        find_r();
        look_at_form();
        return std::move(answer_);
    }

  private:
    void unfinished(std::string message, std::string unsuitable) {
        answer_.problem = {.message = std::move(message), .unfinished = true};
        answer_.unsuitable = std::move(unsuitable);
    }

    // A part of the formula as it was typed: "ln(t)", or "t²" for a column with that at its top.
    std::string text_of(const Expression& e) const {
        const ExpressionPtr typed = without_contents(e);
        if (question_.nameless.empty()) return text_on_one_row(formula_of(*typed));
        return text_on_one_row(formula_of(*with_formulas(typed, question_.nameless)));
    }
    // f(x) without what f does, which is a second part of it here (prepare() in evaluator.hpp)
    static ExpressionPtr without_contents(const Expression& e) {
        Expression copy = e;
        if (copy.kind == Kind::Call) copy.parts.resize(1);
        for (ExpressionPtr& part : copy.parts) part = without_contents(*part);
        return std::make_shared<const Expression>(std::move(copy));
    }

    std::vector<std::string> names_of_columns(bool with_left) const {
        std::vector<std::string> names;
        for (std::size_t c = 0; c < question_.columns.size(); ++c) {
            if (right_columns_[c] || (with_left && left_columns_[c])) {
                names.push_back(question_.titles[c]);
            }
        }
        return names;
    }
    std::string letters_text() const {
        std::vector<std::string> names;
        for (const std::string& letter : question_.letters) names.push_back(shown_name(letter));
        return listed(names);
    }

    // ---- Rows ----

    // The rows with a number in each column that the formula uses. Others are no points.
    void find_rows() {
        std::size_t count = 0;
        std::vector<std::size_t> used;
        for (std::size_t c = 0; c < question_.columns.size(); ++c) {
            if (!left_columns_[c] && !right_columns_[c]) continue;
            used.push_back(c);
            count = std::max(count, question_.columns[c].size());
        }
        for (std::size_t row = 0; row < count; ++row) {
            const auto is_empty = [&](std::size_t c) {
                return std::isnan(question_.columns[c][row]);
            };
            if (std::ranges::none_of(used, is_empty)) rows_.push_back(row);
        }
        used_ = std::move(used);
    }

    // The value of a part for one row, whose numbers get a little larger by `change`.
    double value(const Prepared& part, std::size_t row, double change = 0) {
        for (const std::size_t c : used_) numbers_[c] = question_.columns[c][row] * (1 + change);
        return evaluate(part, question_.angle_mode, numbers_[0], numbers_).value_or(kNone);
    }

    // For each row, the value of a part without letters.
    std::vector<double> values(const ExpressionPtr& part) {
        const Prepared prepared = measure(part);
        std::vector<double> found;
        for (const std::size_t row : rows_) found.push_back(value(prepared, row));
        return found;
    }

    void find_left() {
        constexpr double kPrecision = std::numeric_limits<double>::epsilon() / 2;
        const Prepared& left = question_.left;
        const bool is_column =
            left.expression->kind == Kind::Column || left.expression->kind == Kind::Parameter;
        for (const std::size_t row : rows_) {
            const double y = value(left, row);
            y_.push_back(y);
            double rounding = std::fabs(y) * kPrecision;
            if (!is_column) {  // 1/v: the v is rounded, and so is the result
                const double change = std::fabs(value(left, row, 2 * kPrecision) - y);
                rounding += std::isnan(change) ? 0 : change;
            }
            rounding_.push_back(rounding);
        }
        leave_out(y_, *left.expression);
    }

    // Rows for which a part of the formula has no value are left out: the first one is t = 0 in
    // a + b ln(t).
    void leave_out(const std::vector<double>& values, const Expression& part) {
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (!std::isnan(values[i]) || left_out_.contains(i)) continue;
            const Expression* const without = without_value(part, rows_[i]);
            left_out_.emplace(i, without);
            if (!std::ranges::contains(parts_without_value_, without)) {
                parts_without_value_.push_back(without);
            }
        }
    }

    // And those for which a t is 0 in a/t.
    void leave_out_zeros(const Expression& quotient) {
        const Contents below = contained_.in(*quotient.parts[1]);
        if (below.letters || !below.cells) return;
        std::vector<double> numbers = values(quotient.parts[1]);
        std::ranges::replace(numbers, 0.0, kNone);
        leave_out(numbers, quotient);
    }

    // The smallest part of `e` that has no value for a row: the ln(t) of 2 ln(t) + 1.
    const Expression* without_value(const Expression& e, std::size_t row) {
        const std::size_t count = e.kind == Kind::Call ? 1 : e.parts.size();
        for (std::size_t k = 0; k < count; ++k) {
            if (contained_.in(*e.parts[k]).letters) continue;
            if (std::isnan(value(measure(e.parts[k]), row))) {
                return without_value(*e.parts[k], row);
            }
        }
        return &e;
    }

    // What the columns must be so that a part has a value: "needs t > 0" for ln(t).
    std::string need_of(const Expression& part) {
        const auto needs = [&](std::size_t k, std::string_view what) {
            return std::format("needs {} {} 0", text_of(*part.parts[k]), what);
        };
        if (part.kind == Kind::Divide) return needs(1, "≠");
        if (part.kind == Kind::Power) {  // t^n, t^-2 and t^0.5
            const double exponent =
                contained_.in(*part.parts[1]).constant() ? constant(part.parts[1]) : kNone;
            if (std::trunc(exponent) == exponent) return needs(0, "≠");
            return needs(0, exponent > 0 ? "≥" : ">");
        }
        if (part.kind == Kind::Builtin) {
            if (part.builtin->id == Builtin::Ln || part.builtin->id == Builtin::Log) {
                return needs(0, ">");
            }
            if (part.builtin->id == Builtin::Sqrt) return needs(0, "≥");
        }
        return "no value for some";
    }

    // ---- The model ----

    void make_model() {
        const ExpressionPtr& right = question_.right.expression;
        std::optional<Product> product = ProductFinder(contained_).find(right);
        if (product) {
            const std::string y = text_of(*question_.left.expression);
            if (const std::string why = why_no_ln(*product); !why.empty()) {
                answer_.notes.push_back(
                    std::format("Fitted to {} itself, because ln needs {} above 0", y, why));
                product.reset();
            } else if (!has_sign(*product)) {
                product.reset();
            }
        }
        answer_.has_choice = product.has_value();
        answer_.of_ln = product && !question_.itself;
        const std::size_t last = answer_.of_ln ? ln_step(*product) : step(right);
        if (last + 1 != model_.steps().size()) model_.add(Operation::Add, last, model_.number(0));
        if (!answer_.of_ln) return;
        constexpr double kPrecision = std::numeric_limits<double>::epsilon() / 2;
        for (std::size_t i = 0; i < y_.size(); ++i) {
            const double ln_y = std::log(y_[i]);
            rounding_[i] = rounding_[i] / y_[i] + std::fabs(ln_y) * kPrecision;
            y_[i] = ln_y;
        }
    }

    // Which numbers are not above 0, so that there is no ln of them: "y", or "" if all are.
    std::string why_no_ln(const Product& product) {
        const auto is_positive = [](const std::vector<double>& numbers) {
            return std::ranges::none_of(numbers, [](double number) { return number <= 0; });
        };
        if (!is_positive(y_)) return text_of(*question_.left.expression);
        if (product.base && contained_.in(*product.base).cells) {
            if (!is_positive(values(product.base))) return text_of(*product.base);
        }
        return "";
    }

    bool is_single_letter(const Expression& e) const {
        return contained_.is_letter(e) && count_[contained_.letter_of(e)] == 1;
    }
    double constant(const ExpressionPtr& e) const {
        return evaluate(measure(e), question_.angle_mode).value_or(kNone);
    }

    // Whether the product can be above 0 at all: -2 b^x cannot.
    bool has_sign(const Product& product) {
        bool negative = product.negative;
        for (const Product::Factor& factor : product.constants) {
            if (contained_.in(*factor.expression).letters) return true;
            const double value = constant(factor.expression);
            if (!(value != 0)) return false;
            negative = negative != (value < 0);
        }
        return !negative;
    }

    // ln(a b^x) as ln a + x ln b. A letter that is only there becomes its logarithm, for which the
    // problem is a straight line.
    std::size_t ln_step(const Product& product) {
        bool negative = product.negative;
        for (const Product::Factor& factor : product.constants) {
            if (!contained_.in(*factor.expression).letters) {
                negative = negative != (constant(factor.expression) < 0);
            }
        }
        std::optional<std::size_t> sum;
        const auto add = [&](std::size_t term, bool below) {
            if (!sum) {
                sum = below ? model_.add(Operation::Negate, term) : term;
            } else {
                sum = model_.add(below ? Operation::Subtract : Operation::Add, *sum, term);
            }
        };
        for (const Product::Factor& factor : product.constants) {
            const Expression& e = *factor.expression;
            if (!contained_.in(e).letters) {
                add(model_.number(std::log(std::fabs(constant(factor.expression)))), factor.below);
                continue;
            }
            // The first of them gets the sign that makes all of it positive.
            const bool minus = std::exchange(negative, false);
            if (is_single_letter(e)) {
                add(ln_of_letter(e, minus ? -1 : 1), factor.below);
                continue;
            }
            std::size_t inside = step(factor.expression);
            if (minus) inside = model_.add(Operation::Negate, inside);
            add(model_.add(Operation::Ln, inside), factor.below);
        }
        if (!product.base) {
            add(step(product.exponent), product.below);
            return *sum;
        }
        std::size_t ln_base = 0;
        const Contents base = contained_.in(*product.base);
        if (base.cells) {  // x^n
            std::vector<double> logarithms = values(product.base);
            for (double& number : logarithms) number = std::log(number);
            leave_out(logarithms, *product.base);
            ln_base = model_.input(input(std::move(logarithms)));
        } else if (!base.letters) {
            ln_base = model_.number(std::log(constant(product.base)));
        } else if (is_single_letter(*product.base)) {
            ln_base = ln_of_letter(*product.base, 1);
        } else {
            const std::size_t inside = step(product.base);
            ln_base = model_.add(Operation::Ln, inside);
        }
        const std::size_t exponent = step(product.exponent);
        add(model_.add(Operation::Multiply, exponent, ln_base), product.below);
        return *sum;
    }

    std::size_t ln_of_letter(const Expression& e, int sign) {
        ln_[contained_.letter_of(e)] = sign;
        return model_.unknown(contained_.letter_of(e));
    }

    // The input with these numbers, one for each of the rows.
    std::size_t input(std::vector<double> numbers) {
        const auto is_same = [&](const std::vector<double>& other) {
            return std::ranges::equal(numbers, other, [](double a, double b) {
                return a == b || (std::isnan(a) && std::isnan(b));
            });
        };
        const auto same = std::ranges::find_if(inputs_, is_same);
        const auto place = static_cast<std::size_t>(same - inputs_.begin());
        if (same == inputs_.end()) inputs_.push_back(std::move(numbers));
        return place;
    }

    // The step that calculates a part of the formula. In a function that it calls, `argument` is
    // the step with the x of the function.
    std::size_t step(const ExpressionPtr& e, std::optional<std::size_t> argument = std::nullopt) {
        const Contents contents = contained_.in(*e);
        if (contents.constant()) return model_.number(constant(e));
        // Something like ln(x) or 1/x is calculated only once. The steps of x^2 or x - 3 say more
        // about where the letters can be.
        if (!argument && !contents.letters && !is_polynomial(*e)) {
            std::vector<double> numbers = values(e);
            leave_out(numbers, *e);
            return model_.input(input(std::move(numbers)));
        }
        const auto part = [&](std::size_t k) { return step(e->parts[k], argument); };
        const auto operation = [&](Operation of) {
            const std::size_t first = part(0);
            const std::size_t second = part(1);
            return model_.add(of, first, second);
        };
        switch (e->kind) {
            case Kind::Parameter:
                if (argument) return *argument;
                return model_.input(input(values(e)));
            case Kind::Column:
                if (contents.letters) return model_.unknown(contained_.letter_of(*e));
                return model_.input(input(values(e)));
            case Kind::Negate:
                return model_.add(Operation::Negate, part(0));
            case Kind::Add:
                return operation(Operation::Add);
            case Kind::Subtract:
                return operation(Operation::Subtract);
            case Kind::Multiply:
                return operation(Operation::Multiply);
            case Kind::Divide:
                if (!argument) leave_out_zeros(*e);
                return operation(Operation::Divide);
            case Kind::Power:
                return power_step(*e, argument);
            case Kind::Builtin:
                return builtin_step(*e, argument);
            case Kind::Special:
                return special_step(*e, argument);
            case Kind::Call: {
                const bool usable = unusable_ == nullptr;
                const std::size_t result = step(e->parts[1], part(0));
                if (usable && unusable_ != nullptr) unusable_ = e.get();  // f(b x), not its t!
                return result;
            }
            default:  // derivatives and integrals: the sheet calculates them first
                return model_.number(kNone);
        }
    }

    bool is_polynomial(const Expression& e) {
        const auto all = [&] {
            return std::ranges::all_of(
                e.parts, [this](const ExpressionPtr& part) { return is_polynomial(*part); });
        };
        switch (e.kind) {
            case Kind::Parameter:
            case Kind::Column:
                return true;
            case Kind::Negate:
            case Kind::Add:
            case Kind::Subtract:
            case Kind::Multiply:
                return all();
            case Kind::Divide:
                return contained_.in(*e.parts[1]).constant() && is_polynomial(*e.parts[0]);
            case Kind::Power: {
                const Expression& exponent = *e.parts[1];
                return exponent.kind == Kind::Number && exponent.value >= 1 &&
                       exponent.value <= 9 && std::trunc(exponent.value) == exponent.value &&
                       is_polynomial(*e.parts[0]);
            }
            default:
                return contained_.in(e).constant();
        }
    }

    // A power, which is a root if its exponent is written as a fraction (root_exponent.hpp).
    std::size_t power_step(const Expression& e, std::optional<std::size_t> argument) {
        const Expression& base = *e.parts[0];
        if (base.kind == Kind::Constant && base.builtin->id == Builtin::E) {
            return model_.add(Operation::Exp, step(e.parts[1], argument));
        }
        const std::size_t below = step(e.parts[0], argument);
        const Expression* const quotient = written_quotient(*e.parts[1]);
        if (quotient != nullptr && contained_.in(*quotient).constant()) {
            const double sign = quotient == e.parts[1].get() ? 1 : -1;
            if (const auto fraction = root_exponent(sign * constant(quotient->parts[0]),
                                                    constant(quotient->parts[1]))) {
                return root_step(below, fraction->above, fraction->below);
            }
        }
        return model_.add(Operation::Power, below, step(e.parts[1], argument));
    }

    // The number in step `base` to the power above/index
    std::size_t root_step(std::size_t base, double above, double index) {
        const std::size_t exponent = model_.number(above / index);
        const bool is_odd = std::fmod(index, 2) != 0;
        const bool stays_positive = std::fmod(above, 2) == 0;
        if (!is_odd || index == 1) return model_.add(Operation::Power, base, exponent);
        if (!stays_positive) return model_.add(Operation::OddPower, base, exponent);
        return model_.add(Operation::Power, model_.add(Operation::Abs, base), exponent);
    }

    std::size_t builtin_step(const Expression& e, std::optional<std::size_t> argument) {
        const std::size_t first = step(e.parts[0], argument);
        const bool degrees = question_.angle_mode == expr::AngleMode::Degrees;
        const auto of_angle = [&](Operation operation) {
            if (!degrees) return model_.add(operation, first);
            const std::size_t factor = model_.number(std::numbers::pi / 180);
            return model_.add(operation, model_.add(Operation::Multiply, first, factor));
        };
        const auto angle = [&](Operation operation) {
            const std::size_t radians = model_.add(operation, first);
            if (!degrees) return radians;
            return model_.add(Operation::Multiply, radians, model_.number(180 / std::numbers::pi));
        };
        switch (e.builtin->id) {
            case Builtin::Sqrt:
                return model_.add(Operation::Sqrt, first);
            case Builtin::Cbrt:
                return root_step(first, 1, 3);
            case Builtin::Root:
                if (contained_.in(*e.parts[1]).constant()) {
                    return root_step(first, 1, constant(e.parts[1]));
                } else {
                    const std::size_t index = step(e.parts[1], argument);
                    const std::size_t one = model_.number(1);
                    return model_.add(Operation::Power, first,
                                      model_.add(Operation::Divide, one, index));
                }
            case Builtin::Abs:
                return model_.add(Operation::Abs, first);
            case Builtin::Exp:
                return model_.add(Operation::Exp, first);
            case Builtin::Ln:
                return model_.add(Operation::Ln, first);
            case Builtin::Log:
                return model_.add(Operation::Divide, model_.add(Operation::Ln, first),
                                  model_.number(std::numbers::ln10));
            case Builtin::Sin:
                return of_angle(Operation::Sin);
            case Builtin::Cos:
                return of_angle(Operation::Cos);
            case Builtin::Tan:
                return of_angle(Operation::Tan);
            case Builtin::Asin:
                return angle(Operation::Asin);
            case Builtin::Acos:
                return angle(Operation::Acos);
            case Builtin::Atan:
                return angle(Operation::Atan);
            case Builtin::Pi:
            case Builtin::E:
            case Builtin::Ans:
                break;
        }
        return model_.number(kNone);  // not reached
    }

    // normalpdf(x, m, s) is e^(-((x - m)/s)²/2) / (s √(2π)). The s is not below 0, so that each
    // curve has only one.
    std::size_t special_step(const Expression& e, std::optional<std::size_t> argument) {
        if (is_min_or_max(e)) {
            made_.push_back(with_absolute_value(e));
            return step(made_.back(), argument);
        }
        if (e.special->id != SpecialId::Density ||
            distribution_kind(e) != stats::DistributionKind::Normal) {
            if (unusable_ == nullptr) unusable_ = &e;
            return model_.number(kNone);
        }
        std::size_t from_mean = step(e.parts[0], argument);
        double factor = 1 / std::sqrt(2 * std::numbers::pi);
        std::optional<std::size_t> deviation;
        if (number_parts(e).count == 2) {
            const std::size_t mean = step(e.parts[1], argument);
            from_mean = model_.add(Operation::Subtract, from_mean, mean);
            deviation = model_.add(Operation::Abs, step(e.parts[2], argument));
            from_mean = model_.add(Operation::Divide, from_mean, *deviation);
        }
        const std::size_t square = model_.add(Operation::Multiply, from_mean, from_mean);
        const std::size_t exponent = model_.add(Operation::Multiply, square, model_.number(-0.5));
        const std::size_t height = model_.add(Operation::Multiply, model_.number(factor),
                                              model_.add(Operation::Exp, exponent));
        return deviation ? model_.add(Operation::Divide, height, *deviation) : height;
    }

    // The n of tpdf(x, n) or of n!. Without a letter, these are numbers as all others are.
    void explain_unusable() {
        std::vector<int> count(question_.letters.size(), 0);
        contained_.count(*unusable_, right_columns_, count);
        std::vector<std::string> names;
        for (std::size_t k = 0; k < count.size(); ++k) {
            if (count[k] > 0) names.push_back(shown_name(question_.letters[k]));
        }
        unfinished(
            std::format("A fit cannot look for {} in {}", listed(names), text_of(*unusable_)),
            "cannot be fitted");
    }

    stats::Samples make_samples() {
        stats::Samples samples{.inputs = std::vector<std::vector<double>>(model_.inputs())};
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            if (left_out_.contains(i)) continue;
            for (std::size_t k = 0; k < samples.inputs.size(); ++k) {
                samples.inputs[k].push_back(inputs_[k][i]);
            }
            samples.y.push_back(y_[i]);
            samples.rounding.push_back(rounding_[i]);
        }
        if (!left_out_.empty()) tell_left_out(samples.y.empty());
        return samples;
    }

    void tell_left_out(bool all) {
        const std::string what = parts_without_value_.size() == 1
                                     ? text_of(*parts_without_value_.front())
                                     : "the formula";
        answer_.unsuitable = need_of(*parts_without_value_.front());
        if (all) {
            answer_.problem.message = what + " has no value for any of these points";
            return;
        }
        const std::size_t row = rows_[left_out_.begin()->first] + 1;
        const std::string rows = left_out_.size() == 1
                                     ? std::format("Row {} is", row)
                                     : std::format("{} rows are", left_out_.size());
        answer_.notes.push_back(
            std::format("{} left out, because {} has no value there", rows, what));
    }

    // ---- What was found ----

    void explain(const stats::NoFit& none, std::size_t points) {
        using Reason = stats::NoFit::Reason;
        const std::size_t count = question_.letters.size();
        const std::vector<std::string> across = names_of_columns(false);
        switch (none.reason) {
            case Reason::TooFewSamples:
                if (points < count) {
                    return unfinished(
                        std::format("{} need at least {} points", letters_text(), count),
                        std::format("needs {} points", count));
                }
                if (!across.empty()) {
                    return unfinished(std::format("{} need at least {} points with different {}",
                                                  letters_text(), count, listed(across)),
                                      std::format("needs {} different {}", count, listed(across)));
                }
                return cannot_say(question_.letters, true);  // y = a + b
            case Reason::NoValue:
                if (const Expression* const power =
                        power_without_value(*question_.right.expression)) {
                    return unfinished(std::format("{} needs {} above 0", text_of(*power),
                                                  text_of(*power->parts[0])),
                                      need_of(*power));
                }
                return unfinished(
                    "No numbers were found with which this has a value for all the points",
                    "no value for some");
            case Reason::TooManyUnknowns:
            case Reason::Undetermined: {
                std::vector<std::string> letters;
                for (const std::size_t k : none.unknowns) letters.push_back(question_.letters[k]);
                return cannot_say(letters, none.reason == Reason::TooManyUnknowns);
            }
            case Reason::NoEnd:
                return unfinished(
                    "No numbers are the best: the larger they get, the better this fits", kNoBest);
            case Reason::OutOfRange:
                return unfinished("The numbers would be too large or too small", kNoBest);
        }
    }

    // A part such as x^n where an x is not above 0, or null.
    const Expression* power_without_value(const Expression& e) {
        if (e.kind == Kind::Power && contained_.in(*e.parts[1]).letters &&
            contained_.in(*e.parts[0]).cells && !contained_.in(*e.parts[0]).letters &&
            std::ranges::any_of(values(e.parts[0]), [](double base) { return base <= 0; })) {
            return &e;
        }
        const std::size_t count = e.kind == Kind::Call ? 1 : e.parts.size();
        for (std::size_t k = 0; k < count; ++k) {
            if (const Expression* const found = power_without_value(*e.parts[k])) return found;
        }
        return nullptr;
    }

    // `whatever_y_is`: more points would not help, because the formula has a letter too many.
    void cannot_say(const std::vector<std::string>& letters, bool whatever_y_is) {
        std::vector<std::string> names;
        for (const std::string& letter : letters) names.push_back(shown_name(letter));
        const std::string what =
            std::format("say what {} {}", listed(names), names.size() == 1 ? "is" : "are");
        unfinished(
            whatever_y_is
                ? std::format("No points can {}: other numbers give the same values", what)
                : std::format("These points do not {}: other numbers fit just as well", what),
            kNoBest);
    }

    // Returns false if a number is too large or too small, as the a of a b^x can be where x is a
    // year.
    bool take_letters(const std::vector<double>& unknowns) {
        for (std::size_t k = 0; k < question_.letters.size(); ++k) {
            double number = unknowns[k];
            if (ln_[k] != 0) {
                number = ln_[k] * std::exp(number);
                if (number == 0 || std::isinf(number)) {
                    const std::string letter = shown_name(question_.letters[k]);
                    const std::string_view size = number == 0 ? "small" : "large";
                    unfinished(std::format("{} would be about 10^{:.0f}, which is too {}", letter,
                                           unknowns[k] / std::numbers::ln10, size),
                               std::format("{} is too {}", letter, size));
                    answer_.letters.clear();
                    return false;
                }
            }
            answer_.letters.push_back(number);
            numbers_[question_.columns.size() + k] = number;
        }
        return true;
    }

    // R² says how much of the differences between the y the formula explains. Where it is the same
    // for all the points, that is nothing, however well it fits.
    void find_r_squared(double unexplained) {
        const std::string y = text_of(*question_.left.expression);
        if (std::ranges::none_of(right_columns_, std::identity{})) {
            const Expression& right = *question_.right.expression;
            answer_.notes.push_back(
                contained_.is_letter(right)
                    ? std::format("{} is the mean of {}, so there is no R²", text_of(right), y)
                    : "There is no R², because the right side is the same for all the points");
            return;
        }
        const auto [low, high] = std::ranges::minmax(y_);
        if (high - low <= 2 * std::ranges::max(rounding_)) {
            answer_.notes.push_back(
                std::format("There is no R², because {} is the same for all the points", y));
            return;
        }
        answer_.unexplained = unexplained;
    }

    void find_r() {
        if (answer_.of_ln || question_.letters.size() != 2 || std::isnan(answer_.unexplained) ||
            std::ranges::count(right_columns_, true) != 1) {
            return;
        }
        const auto line =
            StraightFinder(contained_, 2, question_.angle_mode).find(question_.right.expression);
        if (!line) return;
        const std::vector<double>& p = line->at_zero.letters;
        const std::vector<double>& q = line->slope.letters;
        if (p[0] * q[1] == p[1] * q[0]) return;  // not all the straight lines
        double slope = line->slope.constant;
        for (std::size_t k = 0; k < 2; ++k) slope += q[k] * answer_.letters[k];
        answer_.r = std::copysign(std::sqrt(1 - answer_.unexplained), slope);
    }

    // Some formulas can come close to any points, but not with the form that they are for.
    void look_at_form() {
        const Expression& right = *question_.right.expression;
        // A sine through a few points of a wave that is much longer than they are can have almost
        // any height.
        bool is_short = false;
        look_for_short_wave(right, is_short);
        if (is_short) {
            answer_.notes.push_back(
                "The points are less than a quarter of a wave, which can have many forms");
            answer_.unsuitable = "less than ¼ wave";
        }
        if (const Expression* const below = logistic_with_a_gap(right)) {
            answer_.notes.push_back(
                std::format("This has no S shape, but a gap where {} is 0", text_of(*below)));
            answer_.unsuitable = "no S shape";
        }
    }

    // The 1 + a e^(-k x) of a logistic curve, if a is below 0. Or null.
    const Expression* logistic_with_a_gap(const Expression& e) {
        if (e.kind != Kind::Divide || contained_.in(*e.parts[0]).cells) return nullptr;
        const ExpressionPtr& below = e.parts[1];
        if (below->kind != Kind::Add || !contained_.in(*below).cells) return nullptr;
        for (const std::size_t k : {0U, 1U}) {
            const ExpressionPtr& constant = below->parts[k];
            const ExpressionPtr& exponential = below->parts[1 - k];
            if (contained_.in(*constant).cells) continue;
            const std::optional<Product> product = ProductFinder(contained_).find(exponential);
            if (!product) continue;
            const double one = value(measure(constant), rows_[0]);
            const double other = value(measure(exponential), rows_[0]);
            if (one * other < 0) return below.get();
        }
        return nullptr;
    }
    void look_for_short_wave(const Expression& e, bool& found) {
        const Contents contents = contained_.in(e);
        if (!contents.cells || !contents.letters) return;
        if (e.kind == Kind::Builtin &&
            (e.builtin->id == Builtin::Sin || e.builtin->id == Builtin::Cos)) {
            std::vector<double> angles = values(e.parts[0]);
            std::erase_if(angles, [](double angle) { return std::isnan(angle); });
            const auto [low, high] = std::ranges::minmax(angles);
            const bool degrees = question_.angle_mode == expr::AngleMode::Degrees;
            found = found || high - low < (degrees ? 90 : std::numbers::pi / 2);
        }
        const std::size_t count = e.kind == Kind::Call ? 1 : e.parts.size();
        for (std::size_t k = 0; k < count; ++k) look_for_short_wave(*e.parts[k], found);
    }

    const FitQuestion& question_;
    FitAnswer answer_;
    Contained contained_;
    std::vector<ExpressionPtr> made_;  // expressions whose parts others point to
    std::vector<double> numbers_;      // of one row, and then those of the letters
    std::vector<bool> left_columns_;
    std::vector<bool> right_columns_;
    std::vector<int> count_;         // how often each letter is in the formula
    std::vector<std::size_t> used_;  // the columns
    std::vector<std::size_t> rows_;
    std::vector<double> y_;
    std::vector<double> rounding_;
    // The places in rows_ of those that are left out, and the part without a value there
    std::map<std::size_t, const Expression*> left_out_;
    std::vector<const Expression*> parts_without_value_;
    stats::Model model_;
    std::vector<std::vector<double>> inputs_;  // of the model
    const Expression* unusable_ = nullptr;     // a part with a letter that a model cannot have
    // For each letter: 1 or -1 if the model looks for the logarithm of it, or of minus it
    std::vector<int> ln_;
};

}  // namespace

FitAnswer find_letters(const FitQuestion& question) { return LetterFinder(question).find(); }

}  // namespace calc::sheet

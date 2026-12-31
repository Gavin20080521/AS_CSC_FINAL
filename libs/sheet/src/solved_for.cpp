#include "solved_for.hpp"

#include <cstddef>
#include <expected>
#include <string_view>
#include <utility>

#include "simplify.hpp"

namespace calc::sheet {
namespace {

constexpr std::size_t kMostParts = 20000;

// a·y + b, where neither a nor b has a y in it. Null is 0.
struct Linear {
    ExpressionPtr factor{};
    ExpressionPtr rest{};
};
using Found = std::expected<Linear, NotSolvedFor>;

class Solver : private Simplifier {
  public:
    explicit Solver(std::string_view name) : Simplifier(kMostParts), name_(name) {}

    std::expected<ExpressionPtr, NotSolvedFor> solve(const ExpressionPtr& left,
                                                     const ExpressionPtr& right) {
        const Found first = linear(left);
        if (!first) return std::unexpected(first.error());
        const Found second = linear(right);
        if (!second) return std::unexpected(second.error());
        // a·y + b = c·y + d has the y on one side: (a - c)·y = d - b
        const ExpressionPtr factor = difference(first->factor, second->factor);
        if (!factor || is_zero(*factor)) {
            return std::unexpected(NotSolvedFor{NotSolvedFor::Reason::Cancels});
        }
        const ExpressionPtr rest = difference(second->rest, first->rest);
        ExpressionPtr y = rest ? div(rest, factor) : div(integer(0), factor);
        if (too_large()) return std::unexpected(NotSolvedFor{NotSolvedFor::Reason::TooLong});
        return y;
    }

  private:
    Found linear(const ExpressionPtr& e) {
        if (find_variable(*e, name_) == nullptr) return Linear{.rest = e};
        const auto not_linear = [&e] {
            return std::unexpected(NotSolvedFor{NotSolvedFor::Reason::NotLinear, e.get()});
        };
        switch (e->kind) {
            case Kind::Variable:
                return Linear{.factor = integer(1)};
            case Kind::Negate: {
                Found inside = linear(e->parts[0]);
                if (!inside) return inside;
                return Linear{negated(inside->factor), negated(inside->rest)};
            }
            case Kind::Add:
            case Kind::Subtract: {
                const Found first = linear(e->parts[0]);
                if (!first) return first;
                const Found second = linear(e->parts[1]);
                if (!second) return second;
                const bool minus = e->kind == Kind::Subtract;
                return Linear{total(first->factor, second->factor, minus),
                              total(first->rest, second->rest, minus)};
            }
            case Kind::Multiply: {
                const Found first = linear(e->parts[0]);
                if (!first) return first;
                const Found second = linear(e->parts[1]);
                if (!second) return second;
                if (first->factor && second->factor) return not_linear();
                const Linear& with_y = first->factor ? *first : *second;
                const ExpressionPtr& other = first->factor ? second->rest : first->rest;
                return Linear{mul(other, with_y.factor),
                              with_y.rest ? mul(other, with_y.rest) : nullptr};
            }
            case Kind::Divide: {
                if (find_variable(*e->parts[1], name_) != nullptr) return not_linear();
                const Found above = linear(e->parts[0]);
                if (!above) return above;
                const ExpressionPtr& below = e->parts[1];
                return Linear{div(above->factor, below),
                              above->rest ? div(above->rest, below) : nullptr};
            }
            default:
                return not_linear();
        }
    }

    // Null is 0 here too.
    ExpressionPtr negated(const ExpressionPtr& a) { return a ? neg(a) : nullptr; }
    ExpressionPtr total(const ExpressionPtr& a, const ExpressionPtr& b, bool minus) {
        if (!b) return a;
        if (!a) return minus ? neg(b) : b;
        return minus ? sub(a, b) : add(a, b);
    }
    ExpressionPtr difference(const ExpressionPtr& a, const ExpressionPtr& b) {
        return total(a, b, true);
    }

    std::string_view name_;
};

}  // namespace

std::expected<ExpressionPtr, NotSolvedFor> solved_for(std::string_view name,
                                                      const ExpressionPtr& left,
                                                      const ExpressionPtr& right) {
    return Solver(name).solve(left, right);
}

}  // namespace calc::sheet

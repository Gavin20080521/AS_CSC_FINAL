#include "list_names.hpp"

#include <algorithm>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "calc/sheet/special.hpp"
#include "names.hpp"

namespace calc::sheet {
namespace {

// mean(v), but not max(v, 2), which is calculated for each number of v.
bool is_function_of_list(const Expression& e) {
    if (e.kind != Kind::Special || !takes_list(e.special->id)) return false;
    const bool each = e.special->id == SpecialId::Least || e.special->id == SpecialId::Greatest;
    return !each || e.parts.size() == 1;
}

class ListNames {
  public:
    explicit ListNames(const ListPlaces& places) : places_(places) {
        const std::span<const TableNames> tables = places.tables;
        if (places.own) order_.push_back(*places.own);
        for (std::size_t t = tables.size(); t-- > 0;) {
            if (tables[t].line < places.line && places.own != t) order_.push_back(t);
        }
        for (std::size_t t = 0; t < tables.size(); ++t) {
            if (tables[t].line >= places.line && places.own != t) order_.push_back(t);
        }
    }

    std::optional<Problem> problem{};

    // `x` says whether a Parameter is the one of the line: not in ∫(x mean(v), 0, 1), which has its
    // own.
    ExpressionPtr inside(const ExpressionPtr& e, bool x) {
        if (is_function_of_list(*e)) return resolved(e, x);
        if (e->kind == Kind::Index) return index(e, x);
        const bool integral = e->kind == Kind::Integral;
        std::size_t k = 0;
        return with_parts(e, e->parts.size(), [&](const ExpressionPtr& part) {
            const bool own = integral && k++ == 0;
            return inside(part, x && !own);
        });
    }

    ExpressionPtr outside(const ExpressionPtr& e) { return resolved(e, false, true); }

  private:
    // What an expression has besides numbers and what the lines define.
    struct Found {
        std::vector<std::string> columns{};  // of any table
        bool x = false;
        bool nameless = false;  // t^2, which a table has at its top
        bool strange = false;   // the axes x and y, where they cannot be columns
    };

    // v[2] is the second number of v. x[2] is that of a column x, but x[a + 1] is x times a + 1;
    // and where each row has its own value, so is v[t + 1] for the columns v and t.
    ExpressionPtr index(const ExpressionPtr& e, bool x) {
        const ExpressionPtr& of = e->parts[0];
        const ExpressionPtr place = inside(e->parts[1], x);
        const bool second = of->kind == Kind::Parameter && place->kind == Kind::Number;
        ExpressionPtr base = inside(of, x);
        if (!places_.own || !changes(*place, x))
            base = resolved(base, x && (places_.own || second));
        const bool product = base->kind == Kind::Parameter;
        if (!product && base == of && place == e->parts[1]) return e;
        return std::make_shared<const Expression>(
            Expression{.kind = product ? Kind::Multiply : Kind::Index,
                       .from = e->from,
                       .to = e->to,
                       .parts = {base, place}});
    }
    // Whether it has a value for each row of the own table.
    bool changes(const Expression& e, bool x) const {
        Found found;
        collect(e, x, found);
        return found.x || !found.columns.empty();
    }

    // The expression with the columns of one table in the place of its names.
    ExpressionPtr resolved(const ExpressionPtr& e, bool x, bool outside = false) {
        std::vector<std::string> wanted;
        for (const bool with_x : {true, false}) {
            if (with_x && !x) continue;
            for (const std::size_t t : order_) {
                const ExpressionPtr named =
                    places_.nameless.empty() ? e : with_columns(e, places_.nameless[t]);
                Found found;
                collect(*named, x, found);
                if (outside && found.strange) return e;
                if (with_x && !found.x) continue;
                if (named == e) wanted = found.columns;
                const bool all = std::ranges::all_of(found.columns, [&](const std::string& name) {
                    return places_.tables[t].find(name).has_value();
                });
                if (!all || (with_x && !column_of_x(t))) continue;
                if (found.columns.empty() && !found.nameless && !with_x) continue;
                return replaced(named, t, with_x);
            }
        }
        if (wanted.size() > 1 && !problem) {
            for (std::string& name : wanted) name = shown_name(name);
            problem =
                Problem{.message = wanted.size() == 2
                                       ? std::format("No table has both {}", listed(wanted))
                                       : std::format("No table has all of {}", listed(wanted)),
                        .from = e->from,
                        .to = e->to};
        }
        return e;
    }

    void collect(const Expression& e, bool x, Found& found) const {
        if (e.kind == Kind::Variable) {
            if (is_nameless_column(e.name)) {
                found.nameless = true;
            } else if (e.name == "x" || e.name == "y") {
                found.strange = true;
            }
            if (is_column(e.name) && !std::ranges::contains(found.columns, e.name)) {
                found.columns.push_back(e.name);
            }
        } else if (e.kind == Kind::Parameter) {
            if (is_nameless_column(e.name)) {
                found.nameless = true;
            } else {
                found.x = found.x || (x && (places_.own || e.name == "x"));
                found.strange = true;
            }
        }
        const bool integral = e.kind == Kind::Integral;
        for (std::size_t k = 0; k < e.parts.size(); ++k) {
            collect(*e.parts[k], x && !(integral && k == 0), found);
        }
    }

    // Whether the name is one of a column. The names of the lines come before those of tables, but
    // in the formula of a column its own table is first.
    bool is_column(std::string_view name) const {
        if (places_.own && places_.tables[*places_.own].find(name)) return true;
        if (places_.names->variables.contains(name)) return false;
        return std::ranges::any_of(places_.tables, [name](const TableNames& table) {
            return table.find(name).has_value();
        });
    }

    std::optional<std::size_t> column_of_x(std::size_t table) const {
        if (places_.own == table) return 0;
        return places_.own ? std::nullopt : places_.tables[table].find("x");
    }

    ExpressionPtr replaced(const ExpressionPtr& e, std::size_t table, bool x) const {
        const TableNames& names = places_.tables[table];
        if (e->kind == Kind::Variable && (is_column(e->name) || is_nameless_column(e->name))) {
            return named_list(*e, table, *names.find(e->name));
        }
        if (e->kind == Kind::Parameter) {
            if (is_nameless_column(e->name)) return named_list(*e, table, 0);
            return x ? named_list(*e, table, *column_of_x(table)) : e;
        }
        const bool integral = e->kind == Kind::Integral;
        std::size_t k = 0;
        return with_parts(e, e->parts.size(), [&](const ExpressionPtr& part) {
            const bool own = integral && k++ == 0;
            return replaced(part, table, x && !own);
        });
    }

    ExpressionPtr named_list(const Expression& at, std::size_t table, std::size_t column) const {
        const TableNames& names = places_.tables[table];
        const std::string& name = names.columns[column].name;
        return std::make_shared<const Expression>(
            Expression{.kind = Kind::NamedList,
                       .from = at.from,
                       .to = at.to,
                       .value = column_value({table, column}),
                       .name = is_nameless_column(name) ? names.title(column) : name});
    }

    const ListPlaces& places_;
    std::vector<std::size_t> order_{};  // of the tables
};

}  // namespace

std::expected<ExpressionPtr, Problem> with_lists(const ExpressionPtr& e, const ListPlaces& places) {
    if (places.tables.empty()) return e;
    ListNames names(places);
    ExpressionPtr result = names.inside(e, places.x_is_column);
    if (names.problem) return std::unexpected(std::move(*names.problem));
    return result;
}

std::expected<ExpressionPtr, Problem> with_lists_outside(const ExpressionPtr& e,
                                                         const ListPlaces& places) {
    if (places.tables.empty()) return e;
    ListNames names(places);
    ExpressionPtr result = names.outside(e);
    if (names.problem) return std::unexpected(std::move(*names.problem));
    return result;
}

}  // namespace calc::sheet

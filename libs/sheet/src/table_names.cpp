#include "table_names.hpp"

#include <algorithm>
#include <memory>

#include "calc/sheet/formula.hpp"
#include "names.hpp"
#include "table_maker.hpp"

namespace calc::sheet {
namespace {

ExpressionPtr read_formula(const std::string& text, const Names& names, std::string_view axis) {
    const Tokens tokens = tokenize(text);
    if (tokens.problem) return nullptr;
    return read_expression(tokens.tokens, names, axis).value_or(nullptr);
}

}  // namespace

std::optional<std::size_t> TableNames::find(std::string_view name) const {
    const auto column = std::ranges::find(columns, name, &Column::name);
    if (name.empty() || column == columns.end()) return std::nullopt;
    return static_cast<std::size_t>(column - columns.begin());
}

std::string TableNames::title(std::size_t column) const {
    const Column& c = columns[column];
    if (!is_nameless_column(c.name)) return shown_name(c.name);
    const ExpressionPtr formula = read_formula(c.formula, {}, "");
    return formula ? text_on_one_row(formula_of(*formula)) : c.formula;
}

std::vector<NamelessColumn> nameless_columns(const TableNames& table, const Names& names) {
    std::vector<NamelessColumn> found;
    for (std::size_t c = 0; c < table.columns.size(); ++c) {
        const TableNames::Column& column = table.columns[c];
        if (!is_nameless_column(column.name)) continue;
        const ExpressionPtr formula = read_formula(column.formula, names, table.axis());
        if (!formula) continue;
        const Uses uses = uses_of(*formula);
        // The −7 of another line is a number, also if a table has −7 at its top by mistake.
        if (!uses.parameter && uses.variables.empty() && uses.functions.empty()) continue;
        const bool is_known = std::ranges::all_of(
            uses.variables, [&](const std::string& name) { return table.find(name).has_value(); });
        found.push_back({.column = c,
                         .name = column.name,
                         .formula = formula,
                         .in_formulas = c == 0 || (column.typed && !is_known)});
    }
    return found;
}

const NamelessColumn* column_with_formula(const Expression& e,
                                          const std::vector<NamelessColumn>& columns) {
    if (columns.empty()) return nullptr;
    const std::string text = to_text(e);
    const auto same = std::ranges::find_if(
        columns, [&](const NamelessColumn& column) { return to_text(*column.formula) == text; });
    return same == columns.end() ? nullptr : &*same;
}

ExpressionPtr column_at(const Expression& e, const NamelessColumn& column) {
    return std::make_shared<const Expression>(
        Expression{.kind = column.column == 0 ? Kind::Parameter : Kind::Variable,
                   .from = e.from,
                   .to = e.to,
                   .name = column.name});
}

ExpressionPtr with_columns(const ExpressionPtr& e, const std::vector<NamelessColumn>& columns) {
    if (columns.empty()) return e;
    const NamelessColumn* const column = column_with_formula(*e, columns);
    if (column != nullptr && column->in_formulas) return column_at(*e, *column);
    return with_parts(e, e->parts.size(), [&columns](const ExpressionPtr& part) {
        return with_columns(part, columns);
    });
}

ExpressionPtr with_formulas(const ExpressionPtr& e, const std::vector<NamelessColumn>& columns) {
    if (columns.empty()) return e;
    if (e->kind == Kind::Variable || e->kind == Kind::Parameter || e->kind == Kind::Column) {
        const auto column = std::ranges::find(columns, e->name, &NamelessColumn::name);
        return column == columns.end() ? e : column->formula;
    }
    return with_parts(e, e->parts.size(), [&columns](const ExpressionPtr& part) {
        return with_formulas(part, columns);
    });
}

}  // namespace calc::sheet

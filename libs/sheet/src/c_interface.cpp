#include <cstddef>
#include <deque>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "calc/sheet/exact.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc_sheet.h"

namespace sheet = calc::sheet;

struct CalcSheet {
    sheet::Sheet sheet;
    std::vector<CalcLine> lines{};
    // What the pointers in `lines` point to. A deque, because its elements never move.
    std::deque<std::vector<CalcFormula>> formulas{};
    std::deque<std::vector<const char*>> names{};  // and copies
    std::deque<std::vector<CalcRow>> rows{};
    std::deque<std::vector<CalcSolution>> solutions{};
    std::deque<CalcIntegral> integrals{};
    std::vector<CalcPoint> points{};                 // of the last curve
    std::vector<CalcSpecialPoint> special_points{};  // of the last calc_sheet_points()
};

namespace {

CalcFormulaKind c_kind(sheet::FormulaKind kind) {
    switch (kind) {
        case sheet::FormulaKind::Row:
            return CalcFormulaRow;
        case sheet::FormulaKind::Number:
            return CalcFormulaNumber;
        case sheet::FormulaKind::Name:
            return CalcFormulaName;
        case sheet::FormulaKind::Function:
            return CalcFormulaFunction;
        case sheet::FormulaKind::Operator:
            return CalcFormulaOperator;
        case sheet::FormulaKind::Space:
            return CalcFormulaSpace;
        case sheet::FormulaKind::Fraction:
            return CalcFormulaFraction;
        case sheet::FormulaKind::Power:
            return CalcFormulaPower;
        case sheet::FormulaKind::Subscript:
            return CalcFormulaSubscript;
        case sheet::FormulaKind::Root:
            return CalcFormulaRoot;
        case sheet::FormulaKind::Parentheses:
            return CalcFormulaParentheses;
        case sheet::FormulaKind::Absolute:
            return CalcFormulaAbsolute;
        case sheet::FormulaKind::Text:
            return CalcFormulaText;
        case sheet::FormulaKind::Integral:
            return CalcFormulaIntegral;
    }
    return CalcFormulaRow;  // not reached
}

CalcPointKind c_kind(sheet::PointKind kind) {
    switch (kind) {
        case sheet::PointKind::Zero:
            return CalcPointZero;
        case sheet::PointKind::Maximum:
            return CalcPointMaximum;
        case sheet::PointKind::Minimum:
            return CalcPointMinimum;
        case sheet::PointKind::Intersection:
            return CalcPointIntersection;
    }
    return CalcPointZero;  // not reached
}

CalcLineKind c_kind(sheet::LineKind kind) {
    switch (kind) {
        case sheet::LineKind::Empty:
            return CalcLineEmpty;
        case sheet::LineKind::Unfinished:
            return CalcLineUnfinished;
        case sheet::LineKind::Wrong:
            return CalcLineWrong;
        case sheet::LineKind::Number:
            return CalcLineNumber;
        case sheet::LineKind::Variable:
            return CalcLineVariable;
        case sheet::LineKind::Function:
            return CalcLineFunction;
        case sheet::LineKind::Curve:
            return CalcLineCurve;
        case sheet::LineKind::Equation:
            return CalcLineEquation;
    }
    return CalcLineEmpty;  // not reached
}

// `formula` as a C structure, whose parts are kept in `storage`. The texts stay where they are: in
// the sheet.
CalcFormula c_formula(const sheet::Formula& formula,
                      std::deque<std::vector<CalcFormula>>& storage) {
    std::vector<CalcFormula> parts;
    for (const sheet::Formula& part : formula.parts) parts.push_back(c_formula(part, storage));
    const std::vector<CalcFormula>& kept = storage.emplace_back(std::move(parts));
    return {c_kind(formula.kind), formula.text.c_str(), kept.data(), kept.size()};
}

const CalcFormula* c_formula_kept(const sheet::Formula& formula,
                                  std::deque<std::vector<CalcFormula>>& storage) {
    const CalcFormula whole = c_formula(formula, storage);
    return storage.emplace_back(1, whole).data();
}

const CalcFormula* c_formula(const std::optional<sheet::Formula>& formula,
                             std::deque<std::vector<CalcFormula>>& storage) {
    return formula ? c_formula_kept(*formula, storage) : nullptr;
}

}  // namespace

CalcSheet* calc_sheet_create(const char* const* texts, size_t count, bool degrees) {
    const std::vector<std::string> lines(texts, texts + count);
    auto* made = new CalcSheet{sheet::Sheet(
        lines, degrees ? calc::expr::AngleMode::Degrees : calc::expr::AngleMode::Radians)};
    for (const sheet::Line& line : made->sheet.lines()) {
        std::vector<const char*>& missing = made->names.emplace_back();
        for (const std::string& name : line.missing) missing.push_back(name.c_str());
        std::vector<const char*>& copies = made->names.emplace_back();
        for (const std::string& copy : line.copies) copies.push_back(copy.c_str());
        std::vector<CalcRow>& rows = made->rows.emplace_back();
        for (const sheet::ShownValue& row : line.rows) {
            std::vector<const char*>& row_copies = made->names.emplace_back();
            for (const std::string& copy : row.copies) row_copies.push_back(copy.c_str());
            rows.push_back({.formula = c_formula_kept(row.formula, made->formulas),
                            .text = row.text.c_str(),
                            .copies = row_copies.data(),
                            .copy_count = row_copies.size()});
        }
        std::vector<CalcSolution>& solutions = made->solutions.emplace_back();
        for (const sheet::Solution& solution : line.solutions) {
            solutions.push_back({.value = solution.value, .period = solution.period});
        }
        const CalcIntegral* integral = nullptr;
        if (const std::optional<sheet::LineIntegral>& found = line.integral) {
            integral =
                &made->integrals.emplace_back(CalcIntegral{.from = found->from,
                                                           .to = found->to,
                                                           .area = found->area,
                                                           .below = found->below,
                                                           .area_text = found->area_text.c_str(),
                                                           .variable = found->variable.c_str(),
                                                           .between = found->first.has_value(),
                                                           .first = found->first.value_or(0),
                                                           .second = found->second.value_or(0),
                                                           .from_start = found->from_start,
                                                           .from_end = found->from_end,
                                                           .to_start = found->to_start,
                                                           .to_end = found->to_end,
                                                           .from_draggable = found->from_draggable,
                                                           .to_draggable = found->to_draggable});
        }
        made->lines.push_back(
            {.kind = c_kind(line.kind),
             .name = line.name.c_str(),
             .message = line.message.c_str(),
             .missing = missing.data(),
             .missing_count = missing.size(),
             .formula = c_formula(line.formula, made->formulas),
             .result = c_formula(line.result, made->formulas),
             .result_text = line.result_text.c_str(),
             .copies = copies.data(),
             .copy_count = copies.size(),
             .value = line.value.value_or(std::numeric_limits<double>::quiet_NaN()),
             .has_curve = line.has_curve(),
             .adjustable = line.adjustable,
             .decimal = line.decimal,
             .rows = rows.data(),
             .row_count = rows.size(),
             .solutions = solutions.data(),
             .solution_count = solutions.size(),
             .unknown = line.unknown.c_str(),
             .integral = integral});
    }
    return made;
}

void calc_sheet_destroy(CalcSheet* sheet) { delete sheet; }

CalcLine calc_sheet_line(const CalcSheet* sheet, size_t line) { return sheet->lines[line]; }

double calc_sheet_value(const CalcSheet* sheet, size_t line, double x) {
    return sheet->sheet.value_at(line, x);
}

double calc_sheet_slope(const CalcSheet* sheet, size_t line, double x) {
    return sheet->sheet.slope_at(line, x);
}

const CalcPoint* calc_sheet_curve(CalcSheet* sheet, size_t line, double from, double to,
                                  size_t count, double smallest_jump, size_t* point_count) {
    sheet->points.clear();
    for (const sheet::Point& point : sheet->sheet.curve(line, from, to, count, smallest_jump)) {
        sheet->points.push_back({point.x, point.y});
    }
    *point_count = sheet->points.size();
    return sheet->points.data();
}

bool calc_sheet_good_range(const CalcSheet* sheet, size_t line, double from, double to, double* low,
                           double* high) {
    const std::optional<sheet::Range> range = sheet->sheet.good_range(line, from, to);
    if (!range) return false;
    *low = range->low;
    *high = range->high;
    return true;
}

const CalcSpecialPoint* calc_sheet_points(CalcSheet* sheet, const size_t* lines, size_t line_count,
                                          const size_t* others, size_t other_count, double from,
                                          double to, size_t count, double y_scale,
                                          size_t* point_count) {
    const sheet::Search search{.from = from, .to = to, .count = count, .y_scale = y_scale};
    sheet->special_points.clear();
    for (const sheet::SpecialPoint& point :
         sheet->sheet.points({lines, line_count}, {others, other_count}, search)) {
        sheet->special_points.push_back({.x = point.x,
                                         .y = point.y,
                                         .kind = c_kind(point.kind),
                                         .line = point.line,
                                         .other = point.other});
    }
    *point_count = sheet->special_points.size();
    return sheet->special_points.data();
}

double calc_sheet_integrand_value(const CalcSheet* sheet, size_t line, double x) {
    return sheet->sheet.integrand_at(line, x);
}

const CalcPoint* calc_sheet_integrand_curve(CalcSheet* sheet, size_t line, double from, double to,
                                            size_t count, double smallest_jump,
                                            size_t* point_count) {
    sheet->points.clear();
    for (const sheet::Point& point :
         sheet->sheet.integrand_curve(line, from, to, count, smallest_jump)) {
        sheet->points.push_back({point.x, point.y});
    }
    *point_count = sheet->points.size();
    return sheet->points.data();
}

bool calc_exact_input(double value, char* text, size_t size) {
    const std::optional<sheet::ExactNumber> exact = sheet::find_exact(value);
    if (!exact) return false;
    const std::string input = sheet::exact_input(*exact);
    if (size == 0 || input.size() >= size) return false;
    input.copy(text, input.size());
    text[input.size()] = 0;
    return true;
}

bool calc_exact_label(double value, char* text, size_t size) {
    const std::optional<std::string> label = sheet::exact_label(value);
    if (!label || size == 0 || label->size() >= size) return false;
    label->copy(text, label->size());
    text[label->size()] = 0;
    return true;
}

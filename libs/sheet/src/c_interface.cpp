#include <algorithm>
#include <array>
#include <cstddef>
#include <deque>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "calc/sheet/borrowed.hpp"
#include "calc/sheet/completion.hpp"
#include "calc/sheet/copied.hpp"
#include "calc/sheet/editor.hpp"
#include "calc/sheet/exact.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/guarded.hpp"
#include "calc/sheet/heading.hpp"
#include "calc/sheet/pasted.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc/sheet/special.hpp"
#include "calc/sheet/statistics.hpp"
#include "calc/sheet/table.hpp"
#include "calc/sheet/typed.hpp"
#include "calc/stats/distribution.hpp"
#include "calc_sheet.h"
#include "table_maker.hpp"

namespace sheet = calc::sheet;
namespace stats = calc::stats;
using calc::sheet::change_guarded;
using calc::sheet::guarded;

namespace {

// Texts that a function returned last, and the pointers to them.
struct KeptTexts {
    std::vector<std::string> texts{};
    std::vector<const char*> pointers{};

    const char* const* keep(std::vector<std::string> all, std::size_t* count) {
        texts = std::move(all);
        pointers.clear();
        for (const std::string& text : texts) pointers.push_back(text.c_str());
        *count = pointers.size();
        return pointers.data();
    }
};

// Typed rows as C structures. The texts stay where they are: in the rows that they were made from.
struct TypedStorage {
    std::deque<std::vector<CalcTypedItem>> items{};  // a deque, because its elements never move
    std::deque<std::vector<CalcTypedRow>> rows{};
};

}  // namespace

struct CalcSheet {
    sheet::Sheet sheet;
    std::vector<CalcLine> lines{};
    std::vector<sheet::TypedRow> typed{};
    TypedStorage typed_storage{};
    // What the pointers in `lines` point to. A deque, because its elements never move.
    std::deque<std::vector<CalcFormula>> formulas{};
    std::deque<std::vector<const char*>> names{};  // and copies
    std::deque<std::vector<CalcRow>> rows{};
    std::deque<std::vector<CalcSolution>> solutions{};
    std::deque<std::vector<CalcPoint>> line_points{};
    std::deque<CalcIntegral> integrals{};
    std::deque<CalcFit> fits{};
    std::deque<CalcDistribution> distributions{};
    std::deque<CalcProbability> probabilities{};
    std::deque<std::vector<CalcStatistic>> statistic_rows{};
    std::deque<CalcStatistics> statistics{};
    std::deque<CalcHistogram> histograms{};
    std::deque<CalcBoxPlot> box_plots{};
    std::vector<CalcPoint> points{};                 // of the last curve
    std::vector<CalcSpecialPoint> special_points{};  // of the last calc_sheet_points()
    std::string text{};  // of the last calc_sheet_derivative_text() and those like it
    std::array<std::string, 2> random_texts{};
    std::string matrix_name{};
    KeptTexts copied_texts{};  // of the last calls of the functions for copies
    KeptTexts rounded_texts{};
    std::optional<sheet::Formula> whole_line{};
    std::deque<std::vector<CalcFormula>> whole_line_parts{};
    std::optional<sheet::Formula> axis_name{};
    std::deque<std::vector<CalcFormula>> axis_name_parts{};
    std::string latex{};
    std::string mathml{};
    // What calc_sheet_borrow() needs: what the sheet was made with, and what it lends to others.
    std::vector<sheet::PlacedTable> placed{};
    calc::expr::AngleMode angle_mode = calc::expr::AngleMode::Radians;
    std::optional<std::vector<sheet::LentLine>> lent{};
    std::vector<KeptTexts> borrowed{};  // for each line
    std::vector<std::size_t> borrowed_places{};

    // Tables: the columns of each, and what the functions about cells returned last.
    std::vector<std::vector<CalcColumn>> columns{};
    std::string cell_text{};
    std::string copied_text{};
    sheet::Sheet::TableHeadings table_headings{};
    KeptTexts fit_texts{};  // of the last calc_sheet_fit_texts()
    sheet::CellDetail detail{};
    std::vector<const char*> detail_copies{};
    std::deque<std::vector<CalcFormula>> detail_formulas{};
    std::vector<sheet::Statistic> summary{};  // of the last calc_sheet_cells_summary()
    std::vector<CalcStatistic> summary_rows{};
    std::vector<std::string> headings{};
    std::vector<const char*> heading_texts{};
};

struct CalcTable {
    std::shared_ptr<const sheet::TypedTable> typed{};
};

namespace {

constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();

// What calc_pasted_table() returns, and what its pointers point to.
struct Pasted : CalcPasted {
    std::vector<std::string> texts{};
    std::vector<CalcTypedColumn> all_columns{};
};

// Writes `from` to `text`, which has room for `size` bytes, with a 0 at the end. False if that is
// not enough.
bool copy_text(const std::string& from, char* text, size_t size) {
    if (size == 0 || from.size() >= size) return false;
    from.copy(text, from.size());
    text[from.size()] = 0;
    return true;
}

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
        case sheet::FormulaKind::Choice:
            return CalcFormulaChoice;
        case sheet::FormulaKind::Parentheses:
            return CalcFormulaParentheses;
        case sheet::FormulaKind::Brackets:
            return CalcFormulaBrackets;
        case sheet::FormulaKind::Absolute:
            return CalcFormulaAbsolute;
        case sheet::FormulaKind::Text:
            return CalcFormulaText;
        case sheet::FormulaKind::Integral:
            return CalcFormulaIntegral;
        case sheet::FormulaKind::System:
            return CalcFormulaSystem;
        case sheet::FormulaKind::Lines:
            return CalcFormulaLines;
        case sheet::FormulaKind::Matrix:
            return CalcFormulaMatrix;
    }
    return CalcFormulaRow;  // not reached
}

CalcTypedKind c_kind(sheet::TypedKind kind) {
    switch (kind) {
        case sheet::TypedKind::Digit:
            return CalcTypedDigit;
        case sheet::TypedKind::Letter:
            return CalcTypedLetter;
        case sheet::TypedKind::Word:
            return CalcTypedWord;
        case sheet::TypedKind::Upright:
            return CalcTypedUpright;
        case sheet::TypedKind::Lowered:
            return CalcTypedLowered;
        case sheet::TypedKind::Differential:
            return CalcTypedDifferential;
        case sheet::TypedKind::Operator:
            return CalcTypedOperator;
        case sheet::TypedKind::Sign:
            return CalcTypedSign;
        case sheet::TypedKind::Relation:
            return CalcTypedRelation;
        case sheet::TypedKind::Comma:
            return CalcTypedComma;
        case sheet::TypedKind::NextRow:
            return CalcTypedNextRow;
        case sheet::TypedKind::Dots:
            return CalcTypedDots;
        case sheet::TypedKind::Mark:
            return CalcTypedMark;
        case sheet::TypedKind::Wrong:
        case sheet::TypedKind::Caret:  // only while the editor works
            return CalcTypedWrong;
        case sheet::TypedKind::Fraction:
            return CalcTypedFraction;
        case sheet::TypedKind::Power:
            return CalcTypedPower;
        case sheet::TypedKind::Root:
            return CalcTypedRoot;
        case sheet::TypedKind::Choice:
            return CalcTypedChoice;
        case sheet::TypedKind::Parentheses:
            return CalcTypedParentheses;
        case sheet::TypedKind::Brackets:
            return CalcTypedBrackets;
        case sheet::TypedKind::Matrix:
            return CalcTypedMatrix;
        case sheet::TypedKind::Bars:
            return CalcTypedBars;
        case sheet::TypedKind::Integral:
            return CalcTypedIntegral;
    }
    return CalcTypedWrong;  // not reached
}

// A row with the numbers of its places, which count on from `place`.
CalcTypedRow c_row(const sheet::TypedRow& row, std::size_t& place, TypedStorage& storage) {
    std::vector<CalcTypedItem> items;
    for (const sheet::TypedItem& item : row.items) {
        const std::size_t before = place++;
        std::vector<CalcTypedRow> rows(item.rows.size());
        for (std::size_t k = 0; k < rows.size(); ++k) {
            const std::size_t r = sheet::row_in_order(item, k);
            rows[r] = c_row(item.rows[r], place, storage);
        }
        const std::vector<CalcTypedRow>& kept = storage.rows.emplace_back(std::move(rows));
        items.push_back({.kind = c_kind(item.kind),
                         .text = item.text.c_str(),
                         .space = item.space,
                         .joined = item.joined,
                         .open = item.open,
                         .added = item.added,
                         .rows = kept.data(),
                         .row_count = kept.size(),
                         .place = before,
                         .from = item.from,
                         .to = item.to});
    }
    const std::vector<CalcTypedItem>& kept = storage.items.emplace_back(std::move(items));
    return {.items = kept.data(),
            .count = kept.size(),
            .end = place++,
            .after_result = row.after_result};
}

CalcTypedRow c_line(const sheet::TypedRow& row, TypedStorage& storage) {
    std::size_t place = 0;
    return c_row(row, place, storage);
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

CalcColumnKind c_kind(sheet::ColumnKind kind) {
    switch (kind) {
        case sheet::ColumnKind::Typed:
            return CalcColumnTyped;
        case sheet::ColumnKind::Steps:
            return CalcColumnSteps;
        case sheet::ColumnKind::Calculated:
            return CalcColumnCalculated;
        case sheet::ColumnKind::Words:
            return CalcColumnWords;
    }
    return CalcColumnTyped;  // not reached
}

CalcCurveShape c_shape(sheet::CurveShape shape) {
    switch (shape) {
        case sheet::CurveShape::Line:
            return CalcCurveLine;
        case sheet::CurveShape::Steps:
            return CalcCurveSteps;
        case sheet::CurveShape::Dots:
            return CalcCurveDots;
    }
    return CalcCurveLine;  // not reached
}

CalcCellKind c_kind(sheet::CellKind kind) {
    switch (kind) {
        case sheet::CellKind::Empty:
            return CalcCellEmpty;
        case sheet::CellKind::Number:
            return CalcCellNumber;
        case sheet::CellKind::NoValue:
            return CalcCellNoValue;
        case sheet::CellKind::Wrong:
            return CalcCellWrong;
        case sheet::CellKind::Word:
            return CalcCellWord;
    }
    return CalcCellEmpty;  // not reached
}

std::vector<std::string> lines_of(std::string_view text) {
    std::vector<std::string> lines;
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        lines.emplace_back(text.substr(0, end));
        if (end == std::string_view::npos) break;
        text.remove_prefix(end + 1);
        if (text.empty()) lines.emplace_back();
    }
    return lines;
}

const CalcPasted* c_pasted(std::vector<sheet::TypedColumn> columns, std::size_t rows_left_out) {
    auto* pasted = new Pasted{};
    pasted->texts.reserve(2 * columns.size());  // so that they do not move
    for (sheet::TypedColumn& column : columns) {
        const std::string& heading = pasted->texts.emplace_back(std::move(column.heading));
        std::string all;
        for (std::size_t row = 0; row < column.cells.size(); ++row) {
            if (row > 0) all += '\n';
            all += column.cells[row];
        }
        const std::string& cells = pasted->texts.emplace_back(std::move(all));
        pasted->all_columns.push_back({.heading = heading.c_str(), .cells = cells.c_str()});
    }
    pasted->columns = pasted->all_columns.data();
    pasted->column_count = pasted->all_columns.size();
    pasted->rows_left_out = rows_left_out;
    return pasted;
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
        case sheet::LineKind::Points:
            return CalcLinePoints;
        case sheet::LineKind::Fit:
            return CalcLineFit;
        case sheet::LineKind::Distribution:
            return CalcLineDistribution;
        case sheet::LineKind::List:
            return CalcLineList;
        case sheet::LineKind::Matrix:
            return CalcLineMatrix;
        case sheet::LineKind::Statistics:
            return CalcLineStatistics;
        case sheet::LineKind::Histogram:
            return CalcLineHistogram;
        case sheet::LineKind::BoxPlot:
            return CalcLineBoxPlot;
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

stats::DistributionKind cpp_kind(CalcDistributionKind kind) {
    switch (kind) {
        case CalcNormal:
            return stats::DistributionKind::Normal;
        case CalcBinomial:
            return stats::DistributionKind::Binomial;
        case CalcGeometric:
            return stats::DistributionKind::Geometric;
        case CalcPoisson:
            return stats::DistributionKind::Poisson;
        case CalcStudent:
            return stats::DistributionKind::Student;
        case CalcChiSquared:
            return stats::DistributionKind::ChiSquared;
        case CalcFisher:
            return stats::DistributionKind::Fisher;
        case CalcUniform:
            return stats::DistributionKind::Uniform;
        case CalcExponential:
            return stats::DistributionKind::Exponential;
    }
    return stats::DistributionKind::Normal;  // not reached
}

CalcDistributionKind c_kind(stats::DistributionKind kind) {
    switch (kind) {
        case stats::DistributionKind::Normal:
            return CalcNormal;
        case stats::DistributionKind::Binomial:
            return CalcBinomial;
        case stats::DistributionKind::Geometric:
            return CalcGeometric;
        case stats::DistributionKind::Poisson:
            return CalcPoisson;
        case stats::DistributionKind::Student:
            return CalcStudent;
        case stats::DistributionKind::ChiSquared:
            return CalcChiSquared;
        case stats::DistributionKind::Fisher:
            return CalcFisher;
        case stats::DistributionKind::Uniform:
            return CalcUniform;
        case stats::DistributionKind::Exponential:
            return CalcExponential;
    }
    return CalcNormal;  // not reached
}

CalcDistribution c_distribution(const stats::Distribution& distribution) {
    return {c_kind(distribution.kind), distribution.first, distribution.second};
}

stats::Distribution cpp_distribution(const CalcDistribution& distribution) {
    return {cpp_kind(distribution.kind), distribution.first, distribution.second};
}

CalcProbability c_probability(const sheet::LineProbability& probability) {
    const stats::Range& range = probability.range;
    return {.distribution = c_distribution(probability.distribution),
            .variable = probability.variable.c_str(),
            .has_line = probability.line.has_value(),
            .line = probability.line.value_or(0),
            .range = {range.from, range.to, range.with_from, range.with_to},
            .outside = probability.outside,
            .exactly = probability.exactly,
            .from_start = probability.from_start,
            .from_end = probability.from_end,
            .to_start = probability.to_start,
            .to_end = probability.to_end,
            .from_draggable = probability.from_draggable,
            .to_draggable = probability.to_draggable};
}

// The texts stay where they are.
std::vector<CalcStatistic> c_statistics(const std::vector<sheet::Statistic>& rows) {
    std::vector<CalcStatistic> all;
    for (const sheet::Statistic& row : rows) {
        all.push_back({.sign = row.sign.c_str(),
                       .label = row.label.c_str(),
                       .text = row.text.c_str(),
                       .copy = row.copy.c_str()});
    }
    return all;
}

// The names of the distributions, and what their pointers point to.
struct DistributionNames {
    std::deque<sheet::Formula> formulas{};
    std::deque<std::vector<CalcFormula>> storage{};
    std::vector<CalcDistributionName> names{};
};

DistributionNames made_names() {
    DistributionNames made;
    for (const sheet::DistributionName& name : sheet::distribution_names()) {
        const std::string start = "X ~ " + std::string(name.start);
        const bool student = name.kind == stats::DistributionKind::Student;
        const std::string shown = (student ? "T ~ " : "X ~ ") + std::string(name.shown);
        const auto line = [](const std::string& text) {
            return sheet::Sheet({text}, calc::expr::AngleMode::Radians).lines().front();
        };
        made.formulas.push_back(line(shown).formula.value_or(sheet::Formula{}));
        made.names.push_back(
            {.kind = c_kind(name.kind),
             .name = name.name.data(),
             .shown = name.shown.data(),
             .title = name.title.data(),
             .about = name.about.data(),
             .formula = c_formula_kept(made.formulas.back(), made.storage),
             .start = c_distribution(line(start).distribution.value_or(stats::Distribution{}))});
    }
    return made;
}

CalcRow c_row(const sheet::ShownValue& row, CalcSheet& made) {
    std::vector<const char*>& copies = made.names.emplace_back();
    for (const std::string& copy : row.copies) copies.push_back(copy.c_str());
    return {.formula = c_formula_kept(row.formula, made.formulas),
            .text = row.text.c_str(),
            .copies = copies.data(),
            .copy_count = copies.size()};
}

CalcFit c_fit(const sheet::LineFit& fit, CalcSheet& made) {
    std::vector<const char*>& notes = made.names.emplace_back();
    for (const std::string& note : fit.notes) notes.push_back(note.c_str());
    const bool found = !fit.copied.empty();
    return {.table = fit.table,
            .has_column = fit.column.has_value(),
            .column = fit.column.value_or(0),
            .points = fit.points,
            .r_squared = fit.r_squared,
            .r_squared_text = fit.r_squared_text.c_str(),
            .r_text = fit.r_text.c_str(),
            .of_ln = fit.of_ln,
            .has_choice = fit.has_choice,
            .y = c_formula_kept(fit.y, made.formulas),
            .ln_y = fit.has_choice ? c_formula_kept(fit.ln_y, made.formulas) : nullptr,
            .copied = fit.copied.c_str(),
            .label = found ? c_formula_kept(fit.label, made.formulas) : nullptr,
            .residuals = fit.residuals.c_str(),
            .notes = notes.data(),
            .note_count = notes.size(),
            .unsuitable = fit.unsuitable.c_str()};
}

}  // namespace

CalcTable* calc_table_create(const CalcTypedColumn* columns, size_t count,
                             const char* const* steps) {
    std::vector<sheet::TypedColumn> all;
    for (std::size_t c = 0; c < count; ++c) {
        all.push_back({.heading = columns[c].heading, .cells = lines_of(columns[c].cells)});
    }
    std::optional<sheet::TypedSteps> typed_steps;
    if (steps != nullptr) {
        typed_steps = sheet::TypedSteps{.from = steps[0], .to = steps[1], .step = steps[2]};
    }
    return new CalcTable{std::make_shared<const sheet::TypedTable>(std::move(all), typed_steps)};
}

void calc_table_destroy(CalcTable* table) { delete table; }

CalcSheet* calc_sheet_create(const char* const* texts, size_t count, bool degrees,
                             const CalcPlacedTable* tables, size_t table_count,
                             const CalcLineChoice* choices) {
    const std::vector<std::string> lines(texts, texts + count);
    std::vector<std::size_t> fitted_itself;
    std::vector<std::size_t> all_solutions;
    for (std::size_t i = 0; choices != nullptr && i < count; ++i) {
        if (choices[i].fitted_itself) fitted_itself.push_back(i);
        if (choices[i].all_solutions) all_solutions.push_back(i);
    }
    std::vector<sheet::PlacedTable> placed;
    for (std::size_t t = 0; t < table_count; ++t) {
        placed.push_back({.line = tables[t].line, .typed = tables[t].table->typed});
    }
    const auto mode = degrees ? calc::expr::AngleMode::Degrees : calc::expr::AngleMode::Radians;
    sheet::GuardedSheet calculated =
        sheet::guarded_sheet(lines, placed, [&](const auto& some_lines, const auto& some_tables) {
            return sheet::Sheet(some_lines, mode, some_tables, fitted_itself, all_solutions);
        });
    auto* made = new CalcSheet{.sheet = std::move(calculated.sheet), .angle_mode = mode};
    made->placed = std::move(placed);
    for (const sheet::Table& table : made->sheet.tables()) {
        std::vector<CalcColumn> columns;
        const std::size_t t = made->columns.size();
        const bool is_left_out = std::ranges::contains(calculated.tables, t);
        for (const sheet::Column& column : table.columns()) {
            std::vector<const char*>& missing = made->names.emplace_back();
            for (const std::string& name : column.missing) missing.push_back(name.c_str());
            columns.push_back(
                {.kind = c_kind(column.kind),
                 .heading = column.heading.c_str(),
                 .name = column.name.c_str(),
                 .formula = c_formula_kept(column.formula, made->formulas),
                 .note = column.note.c_str(),
                 .problem = is_left_out ? "Calc cannot calculate this table (a mistake in the app)"
                                        : column.problem.message.c_str(),
                 .missing = missing.data(),
                 .missing_count = missing.size(),
                 .plotted = column.plotted,
                 .counts = made->sheet.is_frequency(t, columns.size()),
                 .has_curve = column.curve.has_value(),
                 .curve = column.curve.value_or(0)});
        }
        made->columns.push_back(std::move(columns));
    }
    made->typed.reserve(count);  // so that they do not move
    for (const sheet::Line& line : made->sheet.lines()) {
        std::vector<const char*>& missing = made->names.emplace_back();
        for (const std::string& name : line.missing) missing.push_back(name.c_str());
        std::vector<const char*>& letters = made->names.emplace_back();
        for (const std::string& letter : line.letters) letters.push_back(letter.c_str());
        std::vector<const char*>& copies = made->names.emplace_back();
        for (const std::string& copy : line.copies) copies.push_back(copy.c_str());
        std::vector<CalcRow>& rows = made->rows.emplace_back();
        for (const sheet::ShownValue& row : line.rows) rows.push_back(c_row(row, *made));
        const CalcRow* polar = nullptr;
        if (line.polar) polar = &made->rows.emplace_back(1, c_row(*line.polar, *made)).front();
        std::vector<CalcSolution>& solutions = made->solutions.emplace_back();
        for (const sheet::Solution& solution : line.solutions) {
            solutions.push_back({.value = solution.value, .period = solution.period});
        }
        std::vector<CalcPoint>& points = made->line_points.emplace_back();
        for (const sheet::Point& point : line.points)
            points.push_back({.x = point.x, .y = point.y});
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
        static const sheet::LineHint kNoHint;
        const sheet::LineHint& found_hint = line.hint ? *line.hint : kNoHint;
        const CalcLineHint hint{.message = found_hint.message.c_str(),
                                .written = found_hint.written.c_str(),
                                .write_button = found_hint.write_button.c_str(),
                                .other_written = found_hint.other_written.c_str(),
                                .other_button = found_hint.other_button.c_str(),
                                .use_button = found_hint.use_button.c_str()};
        const CalcDistribution* distribution = nullptr;
        if (line.distribution) {
            distribution = &made->distributions.emplace_back(c_distribution(*line.distribution));
        }
        const CalcProbability* probability = nullptr;
        if (line.probability) {
            probability = &made->probabilities.emplace_back(c_probability(*line.probability));
        }
        const CalcStatistics* statistics = nullptr;
        if (line.statistics) {
            const std::vector<CalcStatistic>& kept =
                made->statistic_rows.emplace_back(c_statistics(line.statistics->rows));
            statistics = &made->statistics.emplace_back(
                CalcStatistics{.rows = kept.data(),
                               .count = kept.size(),
                               .first_count = sheet::kFirstStatistics,
                               .has_table = line.statistics->table.has_value(),
                               .table = line.statistics->table.value_or(0)});
        }
        const CalcHistogram* histogram = nullptr;
        if (line.histogram) {
            const stats::Histogram& found = line.histogram->histogram;
            histogram = &made->histograms.emplace_back(
                CalcHistogram{.width = found.width,
                              .first = found.first,
                              .bars = found.bars.data(),
                              .bar_count = found.bars.size(),
                              .count = line.histogram->count,
                              .has_table = line.histogram->table.has_value(),
                              .table = line.histogram->table.value_or(0),
                              .label = c_formula(line.histogram->label, made->formulas)});
        }
        const CalcBoxPlot* box_plot = nullptr;
        if (line.box_plot) {
            const stats::BoxPlot& box = line.box_plot->box;
            const std::vector<CalcStatistic>& kept =
                made->statistic_rows.emplace_back(c_statistics(line.box_plot->rows));
            box_plot = &made->box_plots.emplace_back(
                CalcBoxPlot{.from = box.from,
                            .lower = box.quartiles.lower,
                            .median = box.quartiles.median,
                            .upper = box.quartiles.upper,
                            .to = box.to,
                            .outliers = box.outliers.data(),
                            .outlier_count = box.outliers.size(),
                            .rows = kept.data(),
                            .row_count = kept.size(),
                            .count = line.box_plot->count,
                            .has_table = line.box_plot->table.has_value(),
                            .table = line.box_plot->table.value_or(0),
                            .label = c_formula(line.box_plot->label, made->formulas)});
        }
        CalcNote note{.message = "", .button = "", .written = ""};
        if (const std::optional<sheet::LineNote>& found = line.note) {
            note = {found->message.c_str(), found->button.c_str(), found->written.c_str()};
        }
        const std::size_t i = made->lines.size();
        const bool is_left_out = std::ranges::contains(calculated.lines, i);
        const sheet::TypedRow& typed = made->typed.emplace_back(sheet::read_typed(
            is_left_out ? lines[i] : line.text, made->sheet.names(i), line.parameter));
        made->lines.push_back(
            {.kind = is_left_out ? CalcLineWrong : c_kind(line.kind),
             .name = line.name.c_str(),
             .parameter = line.parameter.c_str(),
             .problem = {.message = is_left_out
                                        ? "Calc cannot calculate this line (a mistake in the app)"
                                        : line.problem.message.c_str(),
                         .can_wait = line.problem.can_wait,
                         .from = line.problem.from,
                         .to = line.problem.to,
                         .instead = line.problem.instead.c_str()},
             .missing = missing.data(),
             .missing_count = missing.size(),
             .letters = letters.data(),
             .letter_count = letters.size(),
             .typed = c_line(typed, made->typed_storage),
             .formula = c_formula(line.formula, made->formulas),
             .result = c_formula(line.result, made->formulas),
             .result_text = line.result_text.c_str(),
             .copies = copies.data(),
             .copy_count = copies.size(),
             .value = line.value.value_or(std::numeric_limits<double>::quiet_NaN()),
             .polar = polar,
             .has_curve = line.has_curve(),
             .adjustable = line.adjustable,
             .constant = line.constant,
             .decimal = line.decimal,
             .rows = rows.data(),
             .row_count = rows.size(),
             .joined_row_count = line.joined,
             .solutions = solutions.data(),
             .solution_count = solutions.size(),
             .unknown = line.unknown.c_str(),
             .complex_button = line.complex_button.c_str(),
             .points = points.data(),
             .point_count = points.size(),
             .integral = integral,
             .fit = line.fit ? &made->fits.emplace_back(c_fit(*line.fit, *made)) : nullptr,
             .distribution = distribution,
             .probability = probability,
             .statistics = statistics,
             .histogram = histogram,
             .box_plot = box_plot,
             .note = note,
             .added = line.added.c_str(),
             .uses_y = line.y_line.has_value(),
             .y_line = line.y_line.value_or(0),
             .curve_name = line.curve_name.c_str(),
             .hint = hint,
             .wave = line.wave,
             .shape = line.has_curve() ? c_shape(line.shape) : CalcCurveLine});
    }
    return made;
}

void calc_sheet_destroy(CalcSheet* sheet) { delete sheet; }

CalcLine calc_sheet_line(const CalcSheet* sheet, size_t line) { return sheet->lines[line]; }

const char* const* calc_sheet_copied_texts(CalcSheet* sheet, size_t line, size_t row,
                                           size_t* count) {
    const sheet::Line& from = sheet->sheet.lines()[line];
    return sheet->copied_texts.keep(guarded([&] {
                                        return row < from.rows.size()
                                                   ? sheet::copied_texts(from.rows[row])
                                                   : sheet::copied_texts(from);
                                    }),
                                    count);
}

void calc_sheet_borrow(CalcSheet* sheet, CalcSheet* from) {
    if (!from->lent) from->lent = guarded([&] { return sheet::lent_lines(from->sheet); });
    const std::vector<sheet::Borrowed> all = guarded([&] {
        return sheet::borrowed_lines(sheet->sheet, sheet->placed, sheet->angle_mode, *from->lent);
    });
    sheet->borrowed.assign(sheet->lines.size(), {});
    sheet->borrowed_places.assign(sheet->lines.size(), 0);
    std::size_t count = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
        sheet->borrowed[i].keep(all[i].texts, &count);
        sheet->borrowed_places[i] = all[i].place;
    }
}

const char* const* calc_sheet_borrowed(const CalcSheet* sheet, size_t line, size_t* count,
                                       size_t* place) {
    *count = line < sheet->borrowed.size() ? sheet->borrowed[line].pointers.size() : 0;
    *place = *count == 0 ? line : sheet->borrowed_places[line];
    return *count == 0 ? nullptr : sheet->borrowed[line].pointers.data();
}

const char* const* calc_sheet_rounded_texts(CalcSheet* sheet, const char* text, size_t* count) {
    return sheet->rounded_texts.keep(guarded([&] { return sheet::rounded_texts(text); }), count);
}

CalcWholeLine calc_sheet_whole_line(CalcSheet* sheet, size_t line) {
    sheet->whole_line =
        guarded([&] { return sheet::whole_line(sheet->sheet.lines()[line], sheet->typed[line]); });
    sheet->whole_line_parts.clear();
    const auto written = [&](std::string (*write)(const sheet::Formula&)) {
        return sheet->whole_line ? guarded([&] { return write(*sheet->whole_line); }) : "";
    };
    sheet->latex = written(sheet::latex);
    sheet->mathml = written(sheet::mathml);
    return {.formula = c_formula(sheet->whole_line, sheet->whole_line_parts),
            .latex = sheet->latex.c_str(),
            .mathml = sheet->mathml.c_str()};
}

const char* calc_sheet_derivative_text(CalcSheet* sheet, size_t line) {
    sheet->text = guarded([&] { return sheet->sheet.derivative_text(line); });
    return sheet->text.c_str();
}

const char* calc_sheet_integrand_text(CalcSheet* sheet, size_t line) {
    sheet->text = guarded([&] { return sheet->sheet.integrand_text(line); });
    return sheet->text.c_str();
}

const char* calc_sheet_probability_text(CalcSheet* sheet, size_t line) {
    sheet->text = guarded([&] { return sheet->sheet.probability_text(line); });
    return sheet->text.c_str();
}

const char* calc_sheet_statistics_text(CalcSheet* sheet, size_t table, size_t column) {
    sheet->text = guarded([&] { return sheet->sheet.statistics_text(table, column); });
    return sheet->text.c_str();
}

const char* calc_sheet_list_statistics_text(CalcSheet* sheet, size_t line) {
    sheet->text = guarded([&] { return sheet->sheet.statistics_text(line); });
    return sheet->text.c_str();
}

const char* calc_sheet_histogram_text(CalcSheet* sheet, size_t line) {
    sheet->text = guarded([&] { return sheet->sheet.histogram_text(line); });
    return sheet->text.c_str();
}

const char* calc_sheet_box_plot_text(CalcSheet* sheet, size_t line) {
    sheet->text = guarded([&] { return sheet->sheet.box_plot_text(line); });
    return sheet->text.c_str();
}

const char* calc_sheet_bar_text(CalcSheet* sheet, size_t line, size_t bar) {
    const auto& histogram = sheet->sheet.lines()[line].histogram;
    const bool there = histogram && bar < histogram->histogram.bars.size();
    sheet->text = there ? sheet::bar_text(*histogram, bar) : "";
    return sheet->text.c_str();
}

CalcTableHeadings calc_sheet_table_headings(CalcSheet* sheet, size_t line) {
    sheet->table_headings = guarded([&] { return sheet->sheet.table_headings(line); });
    const sheet::Sheet::TableHeadings& all = sheet->table_headings;
    CalcTableHeadings headings{.x = all.x.c_str(),
                               .curve = all.curve.c_str(),
                               .second = all.second.c_str(),
                               .from = "",
                               .to = "",
                               .step = ""};
    if (all.steps) {
        headings.from = all.steps->from.c_str();
        headings.to = all.steps->to.c_str();
        headings.step = all.steps->step.c_str();
    }
    return headings;
}

const CalcDistributionName* calc_distribution_names(size_t* count) {
    static const DistributionNames kNames = made_names();
    *count = kNames.names.size();
    return kNames.names.data();
}

const char* calc_sheet_matrix_name(CalcSheet* sheet) {
    sheet->matrix_name = guarded([&] { return sheet->sheet.matrix_name(); });
    return sheet->matrix_name.c_str();
}

CalcRandomTexts calc_sheet_random_texts(CalcSheet* sheet, CalcDistributionKind kind) {
    sheet->random_texts = guarded([&] { return sheet->sheet.random_texts(cpp_kind(kind)); });
    return {sheet->random_texts[0].c_str(), sheet->random_texts[1].c_str()};
}

bool calc_distribution_is_discrete(CalcDistribution distribution) {
    return stats::is_discrete(cpp_kind(distribution.kind));
}

double calc_distribution_density(CalcDistribution distribution, double x) {
    return stats::density(cpp_distribution(distribution), x);
}

CalcDistributionView calc_distribution_view(CalcDistribution distribution) {
    const stats::View view = stats::good_view(cpp_distribution(distribution));
    return {view.from, view.to, view.top};
}

double calc_distribution_probability(CalcDistribution distribution, CalcProbabilityRange range,
                                     bool outside) {
    const stats::Parts parts = stats::probability(
        cpp_distribution(distribution), {range.from, range.to, range.with_from, range.with_to});
    return outside ? parts.outside : parts.inside;
}

const char* const* calc_sheet_fit_texts(CalcSheet* sheet, size_t table, size_t column,
                                        size_t* count) {
    return sheet->fit_texts.keep(guarded([&] { return sheet->sheet.fit_texts(table, column); }),
                                 count);
}

bool calc_sheet_uses_angles(const CalcSheet* sheet) { return sheet->sheet.uses_angles(); }

double calc_sheet_value(const CalcSheet* sheet, size_t line, double x) {
    return guarded([&] { return sheet->sheet.value_at(line, x); }, kNoValue);
}

double calc_sheet_slope(const CalcSheet* sheet, size_t line, double x) {
    return guarded([&] { return sheet->sheet.slope_at(line, x); }, kNoValue);
}

const CalcPoint* calc_sheet_curve(CalcSheet* sheet, size_t line, double from, double to,
                                  size_t count, double smallest_jump, size_t* point_count) {
    sheet->points.clear();
    for (const sheet::Point& point :
         guarded([&] { return sheet->sheet.curve(line, from, to, count, smallest_jump); })) {
        sheet->points.push_back({point.x, point.y});
    }
    *point_count = sheet->points.size();
    return sheet->points.data();
}

bool calc_sheet_good_range(const CalcSheet* sheet, size_t line, double from, double to, double* low,
                           double* high) {
    const std::optional<sheet::Range> range =
        guarded([&] { return sheet->sheet.good_range(line, from, to); });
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
    for (const sheet::SpecialPoint& point : guarded([&] {
             return sheet->sheet.points({lines, line_count}, {others, other_count}, search);
         })) {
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
    return guarded([&] { return sheet->sheet.integrand_at(line, x); }, kNoValue);
}

const CalcPoint* calc_sheet_integrand_curve(CalcSheet* sheet, size_t line, double from, double to,
                                            size_t count, double smallest_jump,
                                            size_t* point_count) {
    sheet->points.clear();
    for (const sheet::Point& point : guarded(
             [&] { return sheet->sheet.integrand_curve(line, from, to, count, smallest_jump); })) {
        sheet->points.push_back({point.x, point.y});
    }
    *point_count = sheet->points.size();
    return sheet->points.data();
}

CalcTableResult calc_sheet_table(const CalcSheet* sheet, size_t table) {
    const sheet::Table& found = sheet->sheet.tables()[table];
    const std::vector<CalcColumn>& columns = sheet->columns[table];
    return {.line = found.line(),
            .rows = found.rows(),
            .columns = columns.data(),
            .column_count = columns.size()};
}

const double* calc_sheet_column_values(const CalcSheet* sheet, size_t table, size_t column) {
    return sheet->sheet.tables()[table].values(column).data();
}

CalcExtent calc_sheet_column_extent(const CalcSheet* sheet, size_t table, size_t column) {
    const sheet::Extent extent = sheet->sheet.tables()[table].extent(column);
    return {.before = extent.before, .behind = extent.behind};
}

CalcCell calc_sheet_cell(CalcSheet* sheet, size_t table, size_t column, size_t row) {
    sheet::Cell cell = guarded([&] { return sheet->sheet.tables()[table].cell(column, row); });
    sheet->cell_text = std::move(cell.text);
    return {.kind = c_kind(cell.kind),
            .value = cell.value,
            .text = sheet->cell_text.c_str(),
            .behind = cell.behind};
}

CalcCellDetail calc_sheet_cell_detail(CalcSheet* sheet, size_t table, size_t column, size_t row) {
    sheet->detail = guarded([&] { return sheet->sheet.tables()[table].detail(column, row); });
    const sheet::CellDetail& detail = sheet->detail;
    sheet->detail_formulas.clear();
    sheet->detail_copies.clear();
    for (const std::string& copy : detail.copies) sheet->detail_copies.push_back(copy.c_str());
    return {.formula = c_formula(detail.formula, sheet->detail_formulas),
            .text = detail.text.c_str(),
            .copies = sheet->detail_copies.data(),
            .copy_count = sheet->detail_copies.size(),
            .problem = detail.problem.message.c_str(),
            .instead = detail.problem.instead.c_str()};
}

const char* calc_sheet_copied_cell(CalcSheet* sheet, size_t table, size_t column, size_t row) {
    sheet->copied_text = guarded([&] { return sheet->sheet.tables()[table].copied(column, row); });
    return sheet->copied_text.c_str();
}

const char* calc_sheet_cell_input(CalcSheet* sheet, size_t table, size_t column, size_t row) {
    sheet->copied_text = guarded([&] { return sheet->sheet.tables()[table].input(column, row); });
    return sheet->copied_text.c_str();
}

const char* calc_sheet_next_row(CalcSheet* sheet, size_t table) {
    sheet->copied_text = guarded([&] { return sheet->sheet.tables()[table].next_text(); });
    return sheet->copied_text.c_str();
}

const CalcFormula* calc_sheet_axis_name(CalcSheet* sheet, const char* text) {
    sheet->axis_name = guarded([&] { return sheet::axis_name(text); });
    sheet->axis_name_parts.clear();
    return c_formula(sheet->axis_name, sheet->axis_name_parts);
}

const char* calc_sheet_shown_heading(CalcSheet* sheet, size_t table, size_t column) {
    const sheet::Column& from = sheet->sheet.tables()[table].columns()[column];
    sheet->copied_text = guarded([&] {
        const std::string name = sheet::text_on_one_row(from.formula);
        return name + (name.empty() || from.note.empty() ? "" : " ") + from.note;
    });
    return sheet->copied_text.c_str();
}

const char* calc_sheet_rounded_cells(CalcSheet* sheet, const char* cells, size_t places) {
    sheet->copied_text = guarded([&] {
        std::string all;
        for (const std::string& cell : sheet::rounded_cells(lines_of(cells), places)) {
            all += cell + '\n';
        }
        if (!all.empty()) all.pop_back();
        return all;
    });
    return sheet->copied_text.c_str();
}

CalcStatistics calc_sheet_cells_summary(CalcSheet* sheet, size_t table, size_t from_column,
                                        size_t to_column, size_t from_row, size_t to_row) {
    sheet->summary = guarded([&] {
        return sheet->sheet.tables()[table].summary(from_column, to_column, from_row, to_row);
    });
    sheet->summary_rows = c_statistics(sheet->summary);
    const std::size_t count = sheet->summary_rows.size();
    return {.rows = sheet->summary_rows.data(),
            .count = count,
            .first_count = count,
            .has_table = true,
            .table = table};
}

const char* const* calc_sheet_proper_headings(CalcSheet* sheet, const CalcNewHeading* headings,
                                              size_t count) {
    std::vector<sheet::NewHeading> all;
    for (std::size_t c = 0; c < count; ++c) {
        all.push_back(
            {.text = headings[c].text, .typed = headings[c].typed, .is_new = headings[c].is_new});
    }
    sheet->headings.clear();
    sheet->heading_texts.clear();
    std::vector<sheet::ProperHeading> as_typed;
    for (const sheet::NewHeading& heading : all) as_typed.push_back({.text = heading.text});
    for (sheet::ProperHeading& proper :
         guarded([&] { return sheet::proper_headings(all, sheet->sheet.names()); }, as_typed)) {
        sheet->headings.push_back(std::move(proper.text));
    }
    for (const std::string& text : sheet->headings) sheet->heading_texts.push_back(text.c_str());
    return sheet->heading_texts.data();
}

const CalcPasted* calc_pasted_table(const char* text) {
    std::optional<sheet::PastedTable> table =
        guarded([&] { return sheet::read_pasted_table(text); });
    return table ? c_pasted(std::move(table->columns), table->rows_left_out) : nullptr;
}

const CalcPasted* calc_pasted_cells(const char* text) {
    const std::vector<std::vector<std::string>> rows =
        guarded([&] { return sheet::read_pasted_cells(text); }, {std::vector<std::string>{text}});
    std::vector<sheet::TypedColumn> columns(rows.front().size());
    for (const std::vector<std::string>& row : rows) {
        for (std::size_t c = 0; c < row.size(); ++c) columns[c].cells.push_back(row[c]);
    }
    return c_pasted(std::move(columns), 0);
}

void calc_pasted_destroy(const CalcPasted* pasted) { delete static_cast<const Pasted*>(pasted); }

struct CalcEditor {
    sheet::Editor editor;
    TypedStorage storage{};  // of the last calc_editor_state()
    std::string selected{};
    std::pair<std::string, std::string> halves{};  // of the last calc_editor_split()
    std::vector<sheet::Completion> completions{};  // of the last calc_editor_completions()
    std::vector<CalcCompletion> names{};
};

namespace {

bool do_command(sheet::Editor& e, CalcEditorCommand command) {
    switch (command) {
        case CalcEditorErase:
            return e.erase();
        case CalcEditorEraseNext:
            return e.erase_next();
        case CalcEditorLeft:
        case CalcEditorRight:
            return e.move(command == CalcEditorRight);
        case CalcEditorLeftItem:
        case CalcEditorRightItem:
            return e.move(command == CalcEditorRightItem, true);
        case CalcEditorStart:
        case CalcEditorEnd:
            e.move_to_end(command == CalcEditorEnd);
            return true;
        case CalcEditorSelectLeft:
        case CalcEditorSelectRight:
            return e.move(command == CalcEditorSelectRight, false, true);
        case CalcEditorSelectLeftItem:
        case CalcEditorSelectRightItem:
            return e.move(command == CalcEditorSelectRightItem, true, true);
        case CalcEditorSelectToStart:
        case CalcEditorSelectToEnd:
            e.move_to_end(command == CalcEditorSelectToEnd, true);
            return true;
        case CalcEditorSelectAll:
            e.select_all();
            return true;
        case CalcEditorNextBox:
        case CalcEditorPreviousBox:
            return e.move_to_box(command == CalcEditorNextBox);
        case CalcEditorSelectLowerEnd:
            return e.select_lower_end();
        case CalcEditorSelectFirstNumber:
        case CalcEditorSelectLastNumber:
            return e.select_number(command == CalcEditorSelectFirstNumber);
        case CalcEditorFinish:
            e.finish();
            return true;
    }
    return false;  // not reached
}

}  // namespace

CalcEditor* calc_editor_create(const char* text) {
    return new CalcEditor{.editor = sheet::Editor(text)};
}

CalcEditor* calc_editor_copy(const CalcEditor* editor) {
    auto* copy = new CalcEditor{.editor = editor->editor};
    copy->editor.forget_names();
    return copy;
}

void calc_editor_destroy(CalcEditor* editor) { delete editor; }

void calc_editor_set_names(CalcEditor* editor, const CalcSheet* sheet, size_t line) {
    change_guarded(editor->editor, [&](sheet::Editor& e) {
        e.set_names(sheet->sheet.names(line), sheet->sheet.lines()[line].parameter);
        return true;
    });
}

CalcEditorState calc_editor_state(CalcEditor* editor) {
    const sheet::Editor& e = editor->editor;
    editor->storage = {};
    editor->selected = guarded([&] { return e.copy(); });
    CalcEditorState state{.text = e.text().c_str(),
                          .row = c_line(e.row(), editor->storage),
                          .caret = e.number_of(e.caret()),
                          .selection_from = e.number_of(e.caret()),
                          .selection_to = e.number_of(e.caret()),
                          .selected_text = editor->selected.c_str(),
                          .after_space = e.after_space(),
                          .same_step = e.same_step()};
    if (const std::optional<sheet::Selection> selection = e.selection()) {
        state.selection_from = e.number_of({.way = selection->way, .at = selection->first});
        state.selection_to = e.number_of({.way = selection->way, .at = selection->last});
    }
    return state;
}

bool calc_editor_type(CalcEditor* editor, const char* key) {
    return change_guarded(editor->editor, [&](sheet::Editor& e) { return e.type(key); });
}

bool calc_editor_type_name(CalcEditor* editor, const char* name) {
    return change_guarded(editor->editor,
                          [&](sheet::Editor& e) { return sheet::type_name(e, name); });
}

bool calc_editor_type_distribution(CalcEditor* editor, const CalcSheet* sheet, size_t line,
                                   CalcDistributionKind kind) {
    return change_guarded(editor->editor, [&](sheet::Editor& e) {
        return sheet::type_distribution(e, sheet->sheet, line, cpp_kind(kind));
    });
}

bool calc_editor_paste(CalcEditor* editor, const char* text, bool caret_behind) {
    return change_guarded(editor->editor,
                          [&](sheet::Editor& e) { return e.paste(text, caret_behind); });
}

bool calc_editor_put_matrix(CalcEditor* editor, size_t rows, size_t columns) {
    return change_guarded(editor->editor,
                          [&](sheet::Editor& e) { return e.put_matrix(rows, columns); });
}

bool calc_editor_matrix_size(const CalcEditor* editor, size_t* rows, size_t* columns) {
    const auto size = guarded([&] { return editor->editor.matrix_size(); });
    std::tie(*rows, *columns) = size;
    return size.first > 0;
}

bool calc_editor_expects_value(const CalcEditor* editor) {
    return guarded([&] { return editor->editor.expects_value(); });
}

bool calc_editor_split(CalcEditor* editor, const char** before, const char** behind) {
    std::optional<std::pair<std::string, std::string>> halves =
        guarded([&] { return editor->editor.split(); });
    if (!halves) return false;
    editor->halves = std::move(*halves);
    *before = editor->halves.first.c_str();
    *behind = editor->halves.second.c_str();
    return true;
}

bool calc_editor_do(CalcEditor* editor, CalcEditorCommand command) {
    return change_guarded(editor->editor, [&](sheet::Editor& e) { return do_command(e, command); });
}

void calc_editor_put_caret(CalcEditor* editor, size_t place) {
    change_guarded(editor->editor, [&](sheet::Editor& e) {
        e.put_caret(e.place(place));
        return true;
    });
}

void calc_editor_select(CalcEditor* editor, size_t from, size_t to) {
    change_guarded(editor->editor, [&](sheet::Editor& e) {
        e.select(e.place(from), e.place(to));
        return true;
    });
}

void calc_editor_select_item(CalcEditor* editor, size_t place) {
    change_guarded(editor->editor, [&](sheet::Editor& e) {
        e.select_word(e.place(place));
        return true;
    });
}

CalcCompletions calc_editor_completions(CalcEditor* editor, const CalcSheet* sheet, size_t line) {
    sheet::Completions found =
        guarded([&] { return sheet::completions(sheet->sheet, line, editor->editor); });
    editor->completions = std::move(found.names);
    editor->names.clear();
    for (const sheet::Completion& completion : editor->completions) {
        editor->names.push_back({.name = completion.name.c_str(),
                                 .detail = completion.detail.c_str(),
                                 .is_defined = completion.line.has_value(),
                                 .line = completion.line.value_or(0)});
    }
    return {.names = editor->names.data(),
            .count = editor->names.size(),
            .start = editor->editor.number_of(found.start)};
}

bool calc_editor_complete(CalcEditor* editor, size_t name) {
    return name < editor->completions.size() &&
           change_guarded(
               editor->editor,
               [&](sheet::Editor& e) { return sheet::complete(e, editor->completions[name]); });
}

bool calc_editor_row_beside(const CalcEditor* editor, bool above, size_t* place) {
    const auto beside = guarded([&] { return editor->editor.row_beside(above); });
    if (beside) *place = editor->editor.number_of(*beside);
    return beside.has_value();
}

size_t calc_known_name_count(void) { return sheet::known_names().size(); }

CalcKnownName calc_known_name(size_t i) {
    const sheet::KnownName& name = sheet::known_names()[i];
    // They are written in the program, each with a 0 at its end.
    return {.typed = name.typed.data(),
            .detail = name.detail.data(),
            .takes_parentheses = name.takes_parentheses};
}

bool calc_exact_input(double value, char* text, size_t size) {
    const std::optional<sheet::ExactNumber> exact =
        guarded([&] { return sheet::find_exact(value); });
    return exact && copy_text(sheet::exact_input(*exact), text, size);
}

bool calc_exact_label(double value, char* text, size_t size) {
    const std::optional<std::string> label = guarded([&] { return sheet::exact_label(value); });
    return label && copy_text(*label, text, size);
}

bool calc_step_text(double from, double step, double k, bool decimal, char* text, size_t size) {
    return copy_text(sheet::step_text(from, step, k, decimal), text, size);
}

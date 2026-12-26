#include <cstddef>
#include <deque>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "calc/sheet/completion.hpp"
#include "calc/sheet/editor.hpp"
#include "calc/sheet/exact.hpp"
#include "calc/sheet/formula.hpp"
#include "calc/sheet/sheet.hpp"
#include "calc/sheet/typed.hpp"
#include "calc_sheet.h"

namespace sheet = calc::sheet;

namespace {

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
    std::deque<CalcIntegral> integrals{};
    std::vector<CalcPoint> points{};                 // of the last curve
    std::vector<CalcSpecialPoint> special_points{};  // of the last calc_sheet_points()
    std::string text{};  // of the last calc_sheet_derivative_text() or calc_sheet_integrand_text()
};

namespace {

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
        case sheet::TypedKind::Parentheses:
            return CalcTypedParentheses;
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
    made->typed.reserve(count);  // so that they do not move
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
        CalcAngleHint hint{.message = "", .written = "", .write_button = "", .use_button = ""};
        if (const std::optional<sheet::AngleHint>& found = line.hint) {
            hint = {.message = found->message.c_str(),
                    .written = found->written.c_str(),
                    .write_button = found->write_button.c_str(),
                    .use_button = found->use_button.c_str()};
        }
        const sheet::TypedRow& typed = made->typed.emplace_back(
            sheet::read_typed(line.text, made->sheet.names(), line.parameter));
        made->lines.push_back(
            {.kind = c_kind(line.kind),
             .name = line.name.c_str(),
             .problem = {.message = line.problem.message.c_str(),
                         .can_wait = line.problem.can_wait,
                         .from = line.problem.from,
                         .to = line.problem.to,
                         .instead = line.problem.instead.c_str()},
             .missing = missing.data(),
             .missing_count = missing.size(),
             .typed = c_line(typed, made->typed_storage),
             .formula = c_formula(line.formula, made->formulas),
             .result = c_formula(line.result, made->formulas),
             .result_text = line.result_text.c_str(),
             .copies = copies.data(),
             .copy_count = copies.size(),
             .value = line.value.value_or(std::numeric_limits<double>::quiet_NaN()),
             .has_curve = line.has_curve(),
             .adjustable = line.adjustable,
             .constant = line.constant,
             .decimal = line.decimal,
             .rows = rows.data(),
             .row_count = rows.size(),
             .solutions = solutions.data(),
             .solution_count = solutions.size(),
             .unknown = line.unknown.c_str(),
             .integral = integral,
             .uses_y = line.y_line.has_value(),
             .y_line = line.y_line.value_or(0),
             .curve_name = line.curve_name.c_str(),
             .hint = hint,
             .wave = line.wave});
    }
    return made;
}

void calc_sheet_destroy(CalcSheet* sheet) { delete sheet; }

CalcLine calc_sheet_line(const CalcSheet* sheet, size_t line) { return sheet->lines[line]; }

const char* calc_sheet_derivative_text(CalcSheet* sheet, size_t line) {
    sheet->text = sheet->sheet.derivative_text(line);
    return sheet->text.c_str();
}

const char* calc_sheet_integrand_text(CalcSheet* sheet, size_t line) {
    sheet->text = sheet->sheet.integrand_text(line);
    return sheet->text.c_str();
}

bool calc_sheet_uses_angles(const CalcSheet* sheet) { return sheet->sheet.uses_angles(); }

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

struct CalcEditor {
    sheet::Editor editor;
    TypedStorage storage{};  // of the last calc_editor_state()
    std::string selected{};
    std::pair<std::string, std::string> halves{};  // of the last calc_editor_split()
    std::vector<sheet::Completion> completions{};  // of the last calc_editor_completions()
    std::vector<CalcCompletion> names{};
};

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
    editor->editor.set_names(sheet->sheet.names(), sheet->sheet.lines()[line].parameter);
}

CalcEditorState calc_editor_state(CalcEditor* editor) {
    const sheet::Editor& e = editor->editor;
    editor->storage = {};
    editor->selected = e.copy();
    CalcEditorState state{.text = e.text().c_str(),
                          .row = c_line(e.row(), editor->storage),
                          .caret = e.number_of(e.caret()),
                          .selected_text = editor->selected.c_str(),
                          .after_space = e.after_space(),
                          .same_step = e.same_step()};
    state.selection_from = state.selection_to = state.caret;
    if (const std::optional<sheet::Selection> selection = e.selection()) {
        state.selection_from = e.number_of({.way = selection->way, .at = selection->first});
        state.selection_to = e.number_of({.way = selection->way, .at = selection->last});
    }
    return state;
}

bool calc_editor_type(CalcEditor* editor, const char* key) { return editor->editor.type(key); }

bool calc_editor_paste(CalcEditor* editor, const char* text, bool caret_behind) {
    return editor->editor.paste(text, caret_behind);
}

bool calc_editor_split(CalcEditor* editor, const char** before, const char** behind) {
    std::optional<std::pair<std::string, std::string>> halves = editor->editor.split();
    if (!halves) return false;
    editor->halves = std::move(*halves);
    *before = editor->halves.first.c_str();
    *behind = editor->halves.second.c_str();
    return true;
}

bool calc_editor_do(CalcEditor* editor, CalcEditorCommand command) {
    sheet::Editor& e = editor->editor;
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
        case CalcEditorFinish:
            e.finish();
            return true;
    }
    return false;  // not reached
}

void calc_editor_put_caret(CalcEditor* editor, size_t place) {
    editor->editor.put_caret(editor->editor.place(place));
}

void calc_editor_select(CalcEditor* editor, size_t from, size_t to) {
    editor->editor.select(editor->editor.place(from), editor->editor.place(to));
}

void calc_editor_select_item(CalcEditor* editor, size_t place) {
    editor->editor.select_word(editor->editor.place(place));
}

CalcCompletions calc_editor_completions(CalcEditor* editor, const CalcSheet* sheet, size_t line) {
    sheet::Completions found = sheet::completions(sheet->sheet, line, editor->editor);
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
           sheet::complete(editor->editor, editor->completions[name]);
}

bool calc_editor_row_beside(const CalcEditor* editor, bool above, size_t* place) {
    const auto way = editor->editor.row_beside(above);
    if (way) *place = editor->editor.number_of({.way = *way});
    return way.has_value();
}

bool calc_exact_input(double value, char* text, size_t size) {
    const std::optional<sheet::ExactNumber> exact = sheet::find_exact(value);
    return exact && copy_text(sheet::exact_input(*exact), text, size);
}

bool calc_exact_label(double value, char* text, size_t size) {
    const std::optional<std::string> label = sheet::exact_label(value);
    return label && copy_text(*label, text, size);
}

bool calc_step_text(double from, double step, double k, bool decimal, char* text, size_t size) {
    return copy_text(sheet::step_text(from, step, k, decimal), text, size);
}

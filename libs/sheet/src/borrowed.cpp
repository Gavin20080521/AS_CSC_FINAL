#include "calc/sheet/borrowed.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string_view>
#include <utility>

#include "calc/expr/limits.hpp"
#include "calc/sheet/guarded.hpp"

namespace calc::sheet {
namespace {

// Whether the name is somewhere in the text, and right before a ( or a ' if `called`, as the h of
// h(2) and h'(2) is. Whether it is a name there, or only a part of one, the sheet knows.
bool has(std::string_view text, std::string_view name, bool called = false) {
    for (std::size_t at = text.find(name); at != std::string_view::npos;
         at = text.find(name, at + 1)) {
        const std::size_t behind = at + name.size();
        if (!called || (behind < text.size() && (text[behind] == '(' || text[behind] == '\''))) {
            return true;
        }
    }
    return false;
}

// ---- What a sheet lends ----

// A column of a table as a list. Nothing if it has no name or no numbers, if a number is missing
// between others, or if that is too long for a line.
std::optional<LentLine> as_list(const Table& table, std::size_t c) {
    const Column& column = table.columns()[c];
    if (column.name.empty() || column.kind == ColumnKind::Words ||
        !column.problem.message.empty()) {
        return std::nullopt;
    }
    std::span<const double> values = table.values(c);
    while (!values.empty() && std::isnan(values.back())) values = values.first(values.size() - 1);
    if (values.empty()) return std::nullopt;
    std::string text = column.name + " = [";
    for (std::size_t row = 0; row < values.size(); ++row) {
        if (std::isnan(values[row])) return std::nullopt;
        if (row > 0) text += ", ";
        text += table.copied(c, row);
        if (text.size() >= expr::kMaxInputLength) return std::nullopt;
    }
    return LentLine{.text = text + "]", .names = {column.name}};
}

// The letters that a line such as v = u + a t found, and its curve.
void add_fit(const Line& line, std::vector<LentLine>& all) {
    for (const ShownValue& row : line.rows) {
        if (row.copies.empty() || !std::ranges::contains(line.letters, row.name)) continue;
        all.push_back(
            {.text = std::format("{} = {}", row.name, row.copies.back()), .names = {row.name}});
    }
    const std::string& curve = line.fit->copied;  // "v = 0.307 + 1.94t"
    if (curve.starts_with("y = ")) {
        all.push_back({.text = curve, .names = {"y"}});
    } else if (!line.name.empty() && curve.starts_with(line.name + " = ")) {
        all.push_back({.text = std::format("{}({}){}", line.name, line.parameter,
                                           curve.substr(line.name.size())),
                       .names = {line.name},
                       .function = true});
    }
}

// What says what a name in `text` is: a function for the v of v(6), if there is one, or else a
// number or a list. Nothing if none of the lines does.
std::optional<std::size_t> find(const std::vector<LentLine>& all, const std::string& name,
                                std::string_view text) {
    std::optional<std::size_t> found;
    for (std::size_t k = 0; k < all.size(); ++k) {
        if (!std::ranges::contains(all[k].names, name)) continue;
        if (!found || all[k].function == has(text, name, true)) found = k;
    }
    return found;
}

// ---- What another one borrows ----

// Whether the line says what a function is, or tries to: h(t) = 0
bool is_function(const Line& line) {
    const std::string_view text = line.text;
    const std::size_t from = std::min(text.find_first_not_of(' '), text.size());
    return !line.name.empty() && text.substr(from).starts_with(line.name + "(");
}

// Whether its curve is the same for every x, as that of h(t) = 0 is.
bool is_constant(const Sheet& sheet, std::size_t i) {
    if (sheet.lines()[i].kind != LineKind::Function) return false;
    const double first = sheet.value_at(i, 0.37);
    return first == sheet.value_at(i, -1.9) && first == sheet.value_at(i, 14.2);
}

// The lines with the numbers that are chosen, above the sheet itself.
class Trial {
  public:
    Trial(const std::vector<LentLine>& lent, std::set<std::size_t> chosen, const Sheet& sheet,
          const std::vector<PlacedTable>& tables, expr::AngleMode angle_mode)
        : lent_(lent), chosen_(std::move(chosen)) {
        std::vector<std::string> texts;
        for (const std::size_t k : chosen_) texts.push_back(lent[k].text);
        texts.emplace_back(")");  // so that no line goes on from the result of one of them
        first_ = texts.size();
        for (const Line& line : sheet.lines()) texts.push_back(line.text);
        std::vector<PlacedTable> placed = tables;
        for (PlacedTable& table : placed) table.line += first_;
        made_ = guarded([&] { return std::optional<Sheet>(Sheet(texts, angle_mode, placed)); });
    }

    // Line `i` of the sheet, as it is here. Null after a mistake in Calc.
    const Line* line(std::size_t i) const { return made_ ? &made_->lines()[first_ + i] : nullptr; }
    // Whether it is a good function here, whose value changes.
    bool is_good_function(std::size_t i) const {
        return made_ && line(i)->problem.message.empty() && !is_constant(*made_, first_ + i);
    }
    // Whether the lines that had a result still have the same. Not so if ab is 6 there, and the
    // chosen lines have one that says ab = 5. Those that need one of `names` have another result
    // now, which is right: if h(t) = 0 was no equation, h(2) was 0.
    bool keeps(const Sheet& sheet, std::set<std::string> names = {}) const {
        if (!made_) return false;
        const std::vector<Line>& lines = sheet.lines();
        std::vector<bool> changes(lines.size(), false);
        for (bool found = true; found;) {
            found = false;
            for (std::size_t i = 0; i < lines.size(); ++i) {
                const auto is_changed = [&names](const auto& name) { return names.contains(name); };
                if (changes[i] || !(std::ranges::any_of(lines[i].needs, is_changed) ||
                                    (lines[i].ans_line && changes[*lines[i].ans_line]))) {
                    continue;
                }
                changes[i] = found = true;
                if (!lines[i].name.empty()) names.insert(lines[i].name);
                names.insert(lines[i].letters.begin(), lines[i].letters.end());
            }
        }
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const std::string& before = lines[i].result_text;
            if (!changes[i] && !before.empty() && line(i)->result_text != before) return false;
        }
        return true;
    }
    // Whether it goes on from a result, but no line above it has one.
    bool has_no_ans(std::size_t i) const {
        const std::vector<std::string>& needs = line(i)->needs;
        return std::ranges::contains(needs, "Ans") && line(i)->ans_line.value_or(0) < first_;
    }
    // See Borrowed::place. No line further down has an Ans from above it.
    std::size_t place_above(std::size_t i) const {
        const std::vector<Line>& lines = made_->lines();
        std::size_t place = first_ + i;
        for (std::size_t k = place; k < lines.size();) {
            const std::size_t ans = lines[k].ans_line.value_or(place);
            const bool is_above = ans < place && ans >= first_;
            if (is_above) place = ans;
            k = is_above ? place : k + 1;  // it can have an Ans itself
        }
        return place - first_;
    }
    // The chosen lines whose names are in it.
    std::vector<std::size_t> used_by(std::size_t i) const {
        std::vector<std::size_t> all;
        if (!made_) return all;
        for (const std::string& name : line(i)->needs) {
            const auto found = find(lent_, name, line(i)->text);
            if (found && chosen_.contains(*found)) all.push_back(*found);
        }
        return all;
    }

  private:
    const std::vector<LentLine>& lent_;
    std::set<std::size_t> chosen_;
    std::size_t first_ = 0;
    std::optional<Sheet> made_{};
};

class Borrower {
  public:
    Borrower(const Sheet& sheet, const std::vector<PlacedTable>& tables, expr::AngleMode angle_mode,
             const std::vector<LentLine>& lent)
        : sheet_(sheet), tables_(tables), angle_mode_(angle_mode), lent_(lent) {
        for (const Line& line : sheet.lines()) {
            if (!line.name.empty()) own_.emplace(line.name, line.text);
            for (const std::string& letter : line.letters) own_.emplace(letter, line.text);
        }
        for (const std::size_t i : sheet.y_lines()) own_.emplace("y", sheet.lines()[i].text);
        for (const Table& table : sheet.tables()) {
            for (const Column& column : table.columns()) own_.emplace(column.name, "");
        }
    }

    std::vector<Borrowed> borrowed() {
        const std::vector<Line>& lines = sheet_.lines();
        std::vector<Borrowed> all(lines.size());
        if (lent_.empty()) return all;
        std::vector<std::size_t> missing;    // the lines that can miss something
        std::vector<std::size_t> functions;  // and those that say what a function of `lent` is
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const bool is_lent = is_function(lines[i]) && lends_function(lines[i].name);
            if (lines[i].problem.message.empty() && !(is_lent && is_constant(sheet_, i))) continue;
            (is_lent ? functions : missing).push_back(i);
        }

        // With the names of the sheet itself. In a line f(x) = a x^2, only the a is missing then.
        std::vector<std::size_t> both = missing;
        both.insert(both.end(), functions.begin(), functions.end());
        if (std::set<std::size_t> chosen = lines_for(both); !chosen.empty()) {
            const Trial trial(lent_, std::move(chosen), sheet_, tables_, angle_mode_);
            if (trial.keeps(sheet_)) {
                for (const std::size_t i : both) all[i] = taken(trial, i);
            }
            std::erase_if(functions, [&](std::size_t i) {
                const std::vector<std::size_t> used = trial.used_by(i);
                return !used.empty() && trial.is_good_function(i) &&
                       std::ranges::none_of(used,
                                            [this](std::size_t k) { return lent_[k].function; });
            });
        }

        // But f(x) = g(x), where f and g are both functions there, and h(t) = 0 are equations. What
        // is none below the other h, as h(t) = is not, says what h is here.
        const std::map<std::string, std::string, std::less<>> own = own_;
        while (!functions.empty()) {
            own_ = own;
            std::set<std::string> names;
            for (const std::size_t i : functions) names.insert(lines[i].name);
            for (const std::string& name : names) own_.erase(name);
            const Trial equations(lent_, lines_for(functions), sheet_, tables_, angle_mode_);
            const auto is_no_equation = [&equations](std::size_t i) {
                const Line* const line = equations.line(i);
                return line == nullptr || line->kind != LineKind::Equation;
            };
            if (std::erase_if(functions, is_no_equation) > 0) continue;
            if (equations.keeps(sheet_, names)) {
                for (const std::size_t i : functions) all[i] = taken(equations, i);
            }
            break;
        }
        return all;
    }

  private:
    bool lends_function(const std::string& name) const {
        return std::ranges::any_of(lent_, [&name](const LentLine& line) {
            return line.function && std::ranges::contains(line.names, name);
        });
    }

    // Adds line `k` of `lent` if it is not here already, and those that it needs: if the same line
    // is here, it can still miss one. Returns false if one would mean something else here.
    bool add(std::size_t k, std::set<std::size_t>& all) const {
        const LentLine& line = lent_[k];
        const auto is_here = [&](const std::string& name) {
            const auto own = own_.find(name);
            return own != own_.end() && own->second == line.text;
        };
        if (!std::ranges::all_of(line.names, is_here)) {
            if (!all.insert(k).second) return true;
            for (const std::string& name : line.names) {
                if (own_.contains(name)) return false;
            }
        }
        return std::ranges::all_of(line.needs, [&](const std::string& name) {
            const auto other = find(lent_, name, line.text);
            return other && add(*other, all);
        });
    }

    // The lines of `lent` whose names are in the text of one of these lines, with those that they
    // need.
    std::set<std::size_t> lines_for(const std::vector<std::size_t>& lines) const {
        std::set<std::size_t> all;
        for (const std::size_t i : lines) {
            const std::string& text = sheet_.lines()[i].text;
            for (const LentLine& line : lent_) {
                for (const std::string& name : line.names) {
                    if (!has(text, name)) continue;
                    std::set<std::size_t> more = all;
                    if (add(*find(lent_, name, text), more)) all = std::move(more);
                }
            }
        }
        return all;
    }

    // What line `i` takes over.
    Borrowed taken(const Trial& trial, std::size_t i) const {
        std::set<std::size_t> all;
        for (const std::size_t k : trial.used_by(i)) add(k, all);
        // One of them would be the Ans of a line that has none.
        if (all.empty() || trial.has_no_ans(i)) return {};
        // Above h(t) = 0, too: otherwise that would say what h is.
        std::size_t place = i;
        Borrowed borrowed;
        for (const std::size_t k : all) {
            borrowed.texts.push_back(lent_[k].text);
            for (std::size_t other = 0; other < place; ++other) {
                if (std::ranges::contains(lent_[k].names, sheet_.lines()[other].name))
                    place = other;
            }
        }
        borrowed.place = trial.place_above(place);
        return borrowed;
    }

    const Sheet& sheet_;
    const std::vector<PlacedTable>& tables_;
    expr::AngleMode angle_mode_;
    const std::vector<LentLine>& lent_;
    std::map<std::string, std::string, std::less<>> own_;  // the names here, and their lines
};

}  // namespace

std::vector<LentLine> lent_lines(const Sheet& sheet) {
    std::vector<LentLine> all;
    const std::vector<Line>& lines = sheet.lines();
    std::optional<std::size_t> y;  // the last one, as for a line below them
    for (const std::size_t i : sheet.y_lines()) {
        if (lines[i].problem.message.empty()) y = i;
    }
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const Line& line = lines[i];
        if (!line.problem.message.empty()) continue;
        if (line.fit) {
            add_fit(line, all);
            continue;
        }
        LentLine lent{
            .text = line.text, .needs = line.needs, .function = line.kind == LineKind::Function};
        if (y == i) {
            lent.names = {"y"};
        } else if (!line.letters.empty()) {  // the a of P(X < a) = 0.95
            lent.names = line.letters;
        } else if (!line.name.empty() && line.kind != LineKind::Points) {
            lent.names = {line.name};
        } else {
            continue;
        }
        all.push_back(std::move(lent));
    }
    for (const Table& table : sheet.tables()) {
        for (std::size_t c = 0; c < table.columns().size(); ++c) {
            if (std::optional<LentLine> list = as_list(table, c)) all.push_back(std::move(*list));
        }
    }
    // One that needs a line which is not here is of no use, nor one that goes on from Ans.
    const auto lacks_something = [&all](const LentLine& line) {
        return !std::ranges::all_of(line.needs, [&](const std::string& name) {
            return find(all, name, line.text).has_value();
        });
    };
    while (true) {
        const auto useless = std::ranges::find_if(all, lacks_something);
        if (useless == all.end()) return all;
        all.erase(useless);
    }
}

std::vector<Borrowed> borrowed_lines(const Sheet& sheet, const std::vector<PlacedTable>& tables,
                                     expr::AngleMode angle_mode,
                                     const std::vector<LentLine>& lent) {
    return Borrower(sheet, tables, angle_mode, lent).borrowed();
}

}  // namespace calc::sheet

#pragma once

// What a user sees of a line in the sheet of the Mac app, as one text, for the tests that compare
// many lines.

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "calc/sheet/sheet.hpp"

using Texts = std::vector<std::string>;
using Columns = std::vector<calc::sheet::TypedColumn>;

// A sheet with these tables above the lines. Line i of `lines` is line i + tables.size().
inline calc::sheet::Sheet sheet_of(const Texts& lines, const std::vector<Columns>& tables = {}) {
    Texts texts(tables.size());
    texts.insert(texts.end(), lines.begin(), lines.end());
    std::vector<calc::sheet::PlacedTable> placed;
    for (std::size_t i = 0; i < tables.size(); ++i) {
        placed.push_back(
            {.line = i, .typed = std::make_shared<const calc::sheet::TypedTable>(tables[i])});
    }
    return calc::sheet::Sheet(texts, calc::expr::AngleMode::Radians, placed);
}

// What the user sees of a line: its result, or what is wrong with it, with [the part in red] and
// <what a click puts there>; and (the note in gray below it), with <what its button writes>. Each
// space that does not break is a plain one here.
inline std::string said(const calc::sheet::Line& line) {
    std::string text = line.result_text;
    const auto add = [&text](const std::string& more) {
        if (!text.empty()) text += " ";
        text += more;
    };
    const auto& problem = line.problem;
    if (!problem.message.empty()) {
        add((line.kind == calc::sheet::LineKind::Unfinished ? "unfinished: " : "wrong: ") +
            problem.message);
        if (problem.to > problem.from) {
            add("[" + line.text.substr(problem.from, problem.to - problem.from) + "]");
        }
        if (!problem.instead.empty()) add("<" + problem.instead + ">");
    }
    if (line.note) {
        add("(" + line.note->message + ")");
        if (!line.note->button.empty()) add("<" + line.note->written + ">");
    }
    constexpr std::string_view kNoBreak = "\u00A0";
    for (std::size_t at = 0; (at = text.find(kNoBreak, at)) != std::string::npos; ++at) {
        text.replace(at, kNoBreak.size(), " ");
    }
    return text;
}

struct Case {
    std::string line;
    std::string expected;
};

// Checks what each line says below `above`, in a sheet of its own.
inline void check(const Texts& above, const std::vector<Columns>& tables,
                  const std::vector<Case>& cases) {
    for (const Case& test : cases) {
        CAPTURE(test.line);
        Texts lines = above;
        lines.push_back(test.line);
        CHECK(said(sheet_of(lines, tables).lines().back()) == test.expected);
    }
}
inline void check(const std::vector<Case>& cases) { check({}, {}, cases); }

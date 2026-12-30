#include "calc/sheet/guarded.hpp"

#include <memory>
#include <numeric>
#include <optional>

namespace calc::sheet {
namespace {

// A table with as many columns, but nothing in them.
PlacedTable without_cells(const PlacedTable& table) {
    std::vector<TypedColumn> columns(table.typed->columns().size());
    return {.line = table.line,
            .typed = std::make_shared<const TypedTable>(std::move(columns), std::nullopt)};
}

}  // namespace

GuardedSheet guarded_sheet(const std::vector<std::string>& lines,
                           const std::vector<PlacedTable>& tables, const MakeSheet& make) {
    // The parts of the sheet are its tables and then its lines, which use the columns.
    const std::size_t all = tables.size() + lines.size();
    std::vector<bool> left_out(all, false);
    const auto make_first = [&](std::size_t count) {
        std::vector<PlacedTable> some_tables = tables;
        std::vector<std::string> some_lines = lines;
        for (std::size_t i = 0; i < all; ++i) {
            if (i < count && !left_out[i]) continue;
            if (i < tables.size()) {
                some_tables[i] = without_cells(tables[i]);
            } else {
                some_lines[i - tables.size()].clear();
            }
        }
        return make(some_lines, some_tables);
    };

    std::optional<Sheet> sheet = guarded([&] { return std::optional<Sheet>(make(lines, tables)); });
    std::size_t good = 0;  // that many of the first parts lead to no exception
    while (!sheet && good < all) {
        std::size_t bad = all;  // and that many do
        while (bad - good > 1) {
            const std::size_t middle = std::midpoint(good, bad);
            const bool works = guarded([&] {
                make_first(middle);
                return true;
            });
            (works ? good : bad) = middle;
        }
        left_out[good] = true;
        good = bad;
        sheet = guarded([&] { return std::optional<Sheet>(make_first(all)); });
    }

    GuardedSheet made{.sheet = sheet ? std::move(*sheet) : make_first(0)};
    for (std::size_t i = 0; i < all; ++i) {
        if (!left_out[i]) continue;
        if (i < tables.size()) {
            made.tables.push_back(i);
        } else {
            made.lines.push_back(i - tables.size());
        }
    }
    return made;
}

}  // namespace calc::sheet

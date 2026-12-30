#pragma once

#include <cstddef>
#include <exception>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "calc/sheet/sheet.hpp"
#include "calc/sheet/table.hpp"

namespace calc::sheet {

// Nothing that one can type should end with an exception. If something does all the same, that is a
// mistake in Calc, and it must not reach the app, which would end, and end again each time it opens
// the same sheet. With these functions it only costs one line, or one key.

// What `action` returns, or `otherwise` after an exception.
template <typename Action>
std::invoke_result_t<Action> guarded(Action&& action, std::invoke_result_t<Action> otherwise = {}) {
    try {
        return std::forward<Action>(action)();
    } catch (const std::exception&) {
        return otherwise;
    }
}

// Changes `value`, and returns what `change` returns. After an exception it returns false, and the
// value is what it was before.
template <typename Value, typename Change>
bool change_guarded(Value& value, Change&& change) {
    Value before = value;
    try {
        return std::forward<Change>(change)(value);
    } catch (const std::exception&) {
        value = std::move(before);
        return false;
    }
}

struct GuardedSheet {
    Sheet sheet;
    // The lines and the tables that lead to an exception. They are empty in `sheet`.
    std::vector<std::size_t> lines{};
    std::vector<std::size_t> tables{};
};

using MakeSheet =
    std::function<Sheet(const std::vector<std::string>&, const std::vector<PlacedTable>&)>;

// The sheet that `make` reads and calculates, without the lines and the tables that lead to an
// exception. Of two that only do so together, it is without the lower one.
GuardedSheet guarded_sheet(const std::vector<std::string>& lines,
                           const std::vector<PlacedTable>& tables, const MakeSheet& make);

}  // namespace calc::sheet

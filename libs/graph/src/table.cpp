#include "calc/graph/table.hpp"

#include <expected>
#include <format>
#include <utility>

namespace calc::graph {
namespace {

// Whether `error` would come for every x: it is about the function, not about the number that
// it is used with. (An error for one x can hide it: 1/x+A with no A is a division by zero for
// x = 0, and an unknown name for any other x.)
bool is_about_the_function(const expr::Error& error) {
    return error.kind == expr::ErrorKind::Syntax || error.kind == expr::ErrorKind::Circular ||
           error.kind == expr::ErrorKind::Limit;
}

}  // namespace

expr::Result<Table> make_table(std::vector<double> x, std::string_view digits,
                               const expr::Context& context) {
    Table table{std::move(x), {}};
    std::size_t function_calls = 0;  // in the whole table so far
    for (const char digit : digits) {
        Column column{.digit = digit};
        for (const double value : table.x) {
            expr::Result<double> cell =
                expr::evaluate_function(digit, value, context, function_calls);
            if (function_calls > kMaxTableFunctionCalls) {
                return expr::fail(
                    expr::ErrorKind::Limit,
                    std::format("Too much to calculate: the table uses functions more than {} "
                                "times (make it shorter)",
                                kMaxTableFunctionCalls),
                    {});
            }
            if (!cell && is_about_the_function(cell.error())) {
                column.error = std::move(cell.error());
                column.cells.clear();
                break;
            }
            column.cells.push_back(std::move(cell));
        }
        table.columns.push_back(std::move(column));
    }
    return table;
}

}  // namespace calc::graph

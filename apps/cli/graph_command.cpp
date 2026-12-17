#include "graph_command.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <ostream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "calc/expr/error.hpp"
#include "calc/expr/evaluator.hpp"
#include "calc/expr/functions.hpp"
#include "calc/graph/graph.hpp"
#include "calc/graph/svg.hpp"
#include "calc/graph/window.hpp"
#include "calc/session/whole_file.hpp"
#include "command_parts.hpp"
#include "repl.hpp"
#include "session_path.hpp"

namespace calc::cli {
namespace {

namespace fs = std::filesystem;

constexpr std::string_view kGraph = ":graph";
constexpr std::string_view kWindow = ":window";
constexpr std::string_view kSpaces = " \t";

// Where the word "as" starts in a :graph command, or the end of the command if it has none.
std::size_t find_as(std::string_view command) {
    for (std::size_t i = kGraph.size(); i + 2 <= command.size(); ++i) {
        const bool is_word = kSpaces.contains(command[i - 1]) &&
                             (i + 2 == command.size() || kSpaces.contains(command[i + 2]));
        if (is_word && command.substr(i, 2) == "as") return i;
    }
    return command.size();
}

// The file that `name` means: "parabola" is parabola.svg in the folder where calc was started,
// and "~/Desktop/p.svg" is in the home folder. Quotes around it do not belong to it.
std::expected<fs::path, std::string> picture_file(std::string_view name, std::string_view home) {
    if (name.size() >= 2 && name.front() == name.back() &&
        (name.front() == '"' || name.front() == '\'')) {
        name = name.substr(1, name.size() - 2);
    }
    fs::path path(name);
    if (name.starts_with("~/") && !home.empty()) path = fs::path(home) / name.substr(2);
    if (!path.has_filename()) {
        return std::unexpected(std::format("'{}' is not the name of a file", name));
    }
    if (!path.has_extension()) path += ".svg";
    if (path.extension() != ".svg" && path.extension() != ".SVG") {
        return std::unexpected(
            std::format("The picture is an SVG file, so its name must end in .svg, not '{}'",
                        path.extension().string()));
    }
    return path;
}

// Whether calc may write the picture to `path`: nothing is there, or a picture that calc drew.
// Otherwise, why not.
std::expected<void, std::string> check_free(const fs::path& path) {
    std::error_code error;
    const fs::file_type type = fs::status(path, error).type();
    if (type == fs::file_type::not_found) return {};
    if (type == fs::file_type::none) return {};  // cannot be checked: writing it will say why
    if (type == fs::file_type::regular) {
        std::ifstream in(path, std::ios::binary);
        std::array<char, 1000> start{};
        in.read(start.data(), start.size());
        const std::string_view text(start.data(), static_cast<std::size_t>(in.gcount()));
        if (text.contains(graph::kSvgMark)) return {};
    }
    return std::unexpected(std::format(
        "'{}' is already there, and calc did not draw it, so it stays as it is", path.string()));
}

// "x from -10 to 10, y from -10 to 10"
std::string window_text(const graph::Window& window, const session::Session& session) {
    return std::format("x from {} to {}, y from {} to {}", x_text(window.x_min, session),
                       x_text(window.x_max, session), x_text(window.y_min, session),
                       x_text(window.y_max, session));
}

// "Y1", "Y1 and Y2", "Y1, Y2 and Y3"
std::string names_text(const std::vector<std::string>& names) {
    std::string text;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i > 0) text += i + 1 == names.size() ? " and " : ", ";
        text += names[i];
    }
    return text;
}

// A y range in round numbers that shows all the values: 40 to 60 for 41 to 58.5.
std::pair<double, double> round_range(double min, double max) {
    if (!(max - min > 1e-8 * std::max(std::fabs(min), std::fabs(max)))) {  // a level line
        min -= 1;
        max += 1;
    }
    const double size = std::pow(10, std::floor(std::log10(max - min)));  // such as 10 for 17.5
    return {std::floor(min / size) * size, std::ceil(max / size) * size};
}

// What to say about a function that the window does not show at all.
void print_not_in_window(std::ostream& out, const graph::Curve& curve,
                         const session::Session& session) {
    const std::string name = expr::function_name(curve.digit);
    const graph::Window& window = session.window();
    if (!curve.values) {
        out << std::format("Note: {} has no value for any x from {} to {}: {}\n", name,
                           x_text(window.x_min, session), x_text(window.x_max, session),
                           curve.no_value->message);
        return;
    }
    const auto [min, max] = *curve.values;
    out << std::format("Note: {} is not in the window: ", name);
    if (min == max) {
        out << std::format("its value is {}.", x_text(min, session));
    } else {
        out << std::format("its values are from {} to {}.", x_text(min, session),
                           x_text(max, session));
    }
    const auto [from, to] = round_range(min, max);
    const graph::Window better{window.x_min, window.x_max, from, to};
    if (!graph::window_problem(better)) {
        out << std::format(" It is in :window {} {} {} {}", x_text(better.x_min, session),
                           x_text(better.x_max, session), x_text(from, session),
                           x_text(to, session));
    }
    out << '\n';
}

void print_page_error(std::ostream& out, const std::string& problem, const GraphPage& page,
                      std::string_view home) {
    out << std::format("Warning: the page was not opened: {}. The picture is {}\n", problem,
                       display_path(page.picture(), home));
}

}  // namespace

void graph_command(std::ostream& out, const session::Session& session, std::string_view command,
                   GraphPage& page, std::string_view home) {
    const std::size_t as = find_as(command);
    const expr::Context context = session.context();
    const expr::Result<std::string> digits =
        read_functions(command, kGraph.size(), as, context.functions, ":graph Y1 Y2");
    if (!digits) return print_error(out, command, digits.error(), session);
    if (digits->empty()) {
        out << kNoFunctions;
        return;
    }
    // The file is checked before anything is drawn.
    std::optional<fs::path> file;
    if (as < command.size()) {
        const Part name = piece(command, as + 2, command.size());
        const auto fail = [&](const std::string& message, expr::Span span) {
            print_error(out, command, expr::Error{expr::ErrorKind::Argument, message, span},
                        session);
        };
        if (name.text.empty()) {
            return fail("Missing a file name after 'as', as in :graph Y1 as parabola.svg",
                        {as + 2, as + 2});
        }
        const std::expected<fs::path, std::string> path = picture_file(name.text, home);
        if (!path) return fail(path.error(), name.span());
        if (const auto free = check_free(*path); !free) return fail(free.error(), name.span());
        file = *path;
    } else if (!page.has_folder()) {
        out << "Error: There is no folder for the picture, because HOME is not set. Give it a "
               "name, as in :graph Y1 as parabola.svg\n";
        return;
    }

    const expr::Result<graph::Graph> graph = graph::make_graph(session.window(), *digits, context);
    if (!graph) {
        out << std::format("Error: {} (draw fewer functions at once)\n", graph.error().message);
        return;
    }
    std::vector<std::string> names;
    for (const graph::Curve& curve : graph->curves) {
        if (!curve.error) names.push_back(expr::function_name(curve.digit));
    }
    if (!names.empty()) {
        const std::string svg = graph::svg_text(*graph, context.functions);
        out << std::format("Graph of {}: {}\n", names_text(names),
                           window_text(session.window(), session));
        if (file) {
            if (const auto saved = session::write_whole_file(*file, svg); saved) {
                out << std::format("Saved as {}\n", display_path(*file, home));
            } else {
                out << std::format("Warning: not saved: {}.\n", saved.error());
            }
        }
        if (page.has_folder()) {
            if (const auto drawn = page.draw(svg); !drawn) {
                out << std::format("Warning: not shown: {}.\n", drawn.error());
            } else if (!page.can_open()) {
                if (!file) {
                    out << std::format("The picture is {}\n", display_path(page.picture(), home));
                }
            } else if (page.opened()) {
                out << "The open page shows it (:open opens the page again).\n";
            } else if (const auto opened = page.open(); opened) {
                out << std::format("Opened {}: it will show each new graph by itself.\n",
                                   display_path(page.page(), home));
            } else {
                print_page_error(out, opened.error(), page, home);
            }
        }
    }
    for (const graph::Curve& curve : graph->curves) {
        if (!curve.error && curve.pieces.empty()) print_not_in_window(out, curve, session);
    }
    // As in a table: a function with a mistake in it does not keep the others waiting.
    for (const graph::Curve& curve : graph->curves) {
        if (curve.error) print_function_error(out, curve.digit, *curve.error, session);
    }
}

void window_command(std::ostream& out, session::Session& session, std::string_view command) {
    const auto print_window = [&out, &session] {
        out << std::format("Window: {}\n", window_text(session.window(), session));
    };
    const Part argument = piece(command, kWindow.size(), command.size());
    if (argument.text.empty()) {
        print_window();
        out << "  Type :window and four numbers to change it, x from and to, then y, as in\n"
               "  :window -5 5 -3 3, or :window standard for -10 to 10.\n";
        return;
    }
    graph::Window window;
    if (argument.text != "standard") {
        // The numbers: expressions such as 2pi, with spaces between them but not in them. A comma
        // after one does not matter.
        std::vector<Part> numbers;
        for (std::size_t pos = argument.begin; pos < command.size();) {
            const std::size_t begin = command.find_first_not_of(kSpaces, pos);
            if (begin == std::string_view::npos) break;
            pos = std::min(command.find_first_of(kSpaces, begin), command.size());
            std::string_view text = command.substr(begin, pos - begin);
            if (text.size() > 1 && text.ends_with(',')) text.remove_suffix(1);
            numbers.push_back({begin, text});
        }
        const std::array<double*, 4> places = {&window.x_min, &window.x_max, &window.y_min,
                                               &window.y_max};
        const auto fail = [&](const std::string& message) {
            print_error(out, command,
                        expr::Error{expr::ErrorKind::Argument, message, argument.span()}, session);
        };
        if (numbers.size() != places.size()) {
            return fail(
                std::format("A window has four numbers, not {}: x from and to, then y, as "
                            "in :window -5 5 -3 3 (no spaces inside a number)",
                            numbers.size()));
        }
        const expr::Context context = session.context();
        for (std::size_t i = 0; i < numbers.size(); ++i) {
            const expr::Result<double> value = read_number(numbers[i], context);
            if (!value) return print_error(out, command, value.error(), session);
            *places[i] = *value;
        }
        if (const auto problem = graph::window_problem(window)) return fail(*problem);
    }
    const std::optional<std::string> save_error = session.set_window(window);
    print_window();
    if (save_error) out << std::format("Warning: not saved: {}.\n", *save_error);
}

void open_command(std::ostream& out, GraphPage& page, std::string_view home) {
    std::error_code error;
    if (!page.has_folder() || !fs::exists(page.picture(), error)) {
        out << "Error: There is no graph yet. Draw one, as in :graph Y1\n";
        return;
    }
    if (!page.can_open()) {
        out << std::format("The last graph is {}\n", display_path(page.picture(), home));
        return;
    }
    if (const auto opened = page.open(); opened) {
        out << std::format("Opened {}\n", display_path(page.page(), home));
    } else {
        print_page_error(out, opened.error(), page, home);
    }
}

}  // namespace calc::cli

#include "calc/graph/svg.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <utility>
#include <vector>

#include "calc/expr/display.hpp"
#include "calc/expr/utf8.hpp"

namespace calc::graph {
namespace {

// ---- How the picture looks ----
// All lengths are in pixels of the picture.

constexpr double kPlot = kColumns;     // the side of the square that shows the window
constexpr double kMarginRight = 24;    // half of the last number under it, if not longer
constexpr double kMarginBottom = 36;   // the numbers under the plot
constexpr double kMarginLeft = 48;     // the numbers on its left, if they are not longer
constexpr double kLegendTop = 36;      // the middle of the first line of the legend
constexpr double kLegendLine = 24;     // from one line of the legend to the next
constexpr double kLegendKey = 22;      // the length of the piece of line next to a definition
constexpr double kLetter = 7.6;        // about as wide as a character in the font below
constexpr std::size_t kMaxTitle = 70;  // characters of a definition in the legend

// The colors of Y1 to Y8, always the same for the same function. This order is known to work
// for people with color blindness, as far as that is possible with eight colors; the names next
// to the curves say it without colors. Y9 and Y0 have the first two again, with dashes.
constexpr std::array<std::string_view, 8> kColors = {"#257de0", "#f47230", "#00b894", "#f2a600",
                                                     "#ee7fac", "#008a17", "#6a4ce2", "#ec4647"};
constexpr std::string_view kTextColor = "#191919";
constexpr std::string_view kNumberColor = "#666666";
constexpr std::string_view kGridColor = "#e7e7e7";
constexpr std::string_view kAxisColor = "#8a8a8a";

// Y1 has place 0, Y9 has 8 and Y0 has 9.
std::size_t place_of(char digit) {
    return static_cast<std::size_t>(expr::FunctionOrder::place(digit));
}

std::string_view color_of(char digit) { return kColors[place_of(digit) % kColors.size()]; }

// How the curve of the function with this digit is drawn, as attributes of a path.
std::string stroke_of(char digit) {
    const bool dashes = place_of(digit) >= kColors.size();
    return std::format(
        "fill=\"none\" stroke=\"{}\"{} stroke-width=\"2\" stroke-linecap=\"round\" "
        "stroke-linejoin=\"round\"",
        color_of(digit), dashes ? " stroke-dasharray=\"9 6\"" : "");
}

// ---- Texts ----

// A length or a place in the picture: at most 2 decimals, "348", "36.5".
std::string pixels(double value) {
    std::string text = std::format("{:.2f}", value);
    while (text.back() == '0') text.pop_back();
    if (text.back() == '.') text.pop_back();
    return text == "-0" ? "0" : text;
}

// `text` inside an SVG file, where <, > and & mean something else.
std::string escaped(std::string_view text) {
    std::string result;
    for (const char c : text) {
        if (c == '<') {
            result += "&lt;";
        } else if (c == '>') {
            result += "&gt;";
        } else if (c == '&') {
            result += "&amp;";
        } else if (c == '\t') {
            result += ' ';
        } else {
            result += c;
        }
    }
    return result;
}

// A number at the edge of the plot, or of the window: as in NORMAL FLOAT, with a real minus sign.
std::string number_text(double value) {
    std::string text = expr::format_for_display(value);
    for (std::size_t i = text.find('-'); i != std::string::npos; i = text.find('-', i)) {
        text.replace(i, 1, "−");
    }
    return text;
}

std::size_t characters(std::string_view text) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < text.size(); i += expr::decode_utf8(text, i).length) ++count;
    return count;
}

double width_of(std::string_view text) { return kLetter * static_cast<double>(characters(text)); }

// "Y1 = x^2-2", cut off with "…" if it is very long.
std::string title_of(char digit, const expr::Functions& functions) {
    const std::string title = expr::definition_text(digit, functions.at(digit));
    if (characters(title) <= kMaxTitle) return title;
    std::size_t end = 0;
    for (std::size_t n = 1; n < kMaxTitle; ++n) end += expr::decode_utf8(title, end).length;
    return title.substr(0, end) + "…";
}

// ---- The numbers at the edges ----

// The multiples of 1, 2 or 5 times a power of ten that are in the window from `min` to `max`: the
// smallest of these steps that gives at most 11 of them. From -10 to 10: -10, -8, ... 10.
std::vector<double> grid_values(double min, double max) {
    const double smallest = (max - min) / 10;
    int exponent = static_cast<int>(std::floor(std::log10(smallest)));
    int digit = 1;
    const auto step = [&] { return digit * std::pow(10, exponent); };
    while (step() < smallest * (1 - 1e-9)) {
        if (digit == 5) {
            digit = 1;
            ++exponent;
        } else {
            digit = digit == 1 ? 2 : 5;
        }
    }
    std::vector<double> values;
    for (double k = std::ceil(min / step() - 1e-9); k * step() <= max + 1e-9 * step(); ++k) {
        values.push_back(k * step());  // the numbers shown have 10 digits: no rounding error there
    }
    return values;
}

// ---- The picture ----

// A rectangle that a name next to a curve takes.
struct Box {
    double left = 0;
    double top = 0;
    double right = 0;
    double bottom = 0;

    // Whether there are less than 6 pixels between them in both directions.
    bool is_near(const Box& other) const {
        return left < other.right + 6 && other.left < right + 6 && top < other.bottom + 6 &&
               other.top < bottom + 6;
    }
};

class Picture {
  public:
    Picture(const Graph& graph, const expr::Functions& functions)
        : window_(graph.window),
          x_numbers_(grid_values(window_.x_min, window_.x_max)),
          y_numbers_(grid_values(window_.y_min, window_.y_max)) {
        // Long numbers need more room: on the left of the plot, and at both ends under it.
        for (const double y : y_numbers_) {
            left_ = std::max(left_, 16 + width_of(number_text(y)));
        }
        for (const double x : x_numbers_) {
            widest_x_number_ = std::max(widest_x_number_, width_of(number_text(x)));
        }
        left_ = std::max(left_, 4 + widest_x_number_ / 2);
        const double right = std::max(kMarginRight, 4 + widest_x_number_ / 2);
        const std::string legend = legend_text(graph, functions);  // sets top_
        const double width = left_ + kPlot + right;
        const double height = top_ + kPlot + kMarginBottom;

        text_ = std::format(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"{0}\" height=\"{1}\" "
            "viewBox=\"0 0 {0} {1}\" role=\"img\" font-size=\"13\" "
            "font-family=\"system-ui, -apple-system, 'Segoe UI', sans-serif\">\n{2}\n"
            "<title>{3}</title>\n"
            "<rect width=\"100%\" height=\"100%\" fill=\"#ffffff\"/>\n",
            pixels(width), pixels(height), kSvgMark, escaped(caption(graph, functions)));
        add_grid();
        for (const Curve& curve : graph.curves) add_curve(curve);
        for (const Curve& curve : graph.curves) add_name(curve);
        text_ += legend;
        text_ += "</svg>\n";
    }

    std::string text() && { return std::move(text_); }

  private:
    // The place in the picture of an x or a y of the window.
    double column(double x) const {
        return left_ + (x - window_.x_min) / (window_.x_max - window_.x_min) * kPlot;
    }
    double row(double y) const {
        return top_ + (window_.y_max - y) / (window_.y_max - window_.y_min) * kPlot;
    }

    // What the picture shows, for programs that read it aloud and as a hint over it.
    std::string caption(const Graph& graph, const expr::Functions& functions) const {
        std::string text;
        for (const Curve& curve : graph.curves) {
            if (!curve.error) text += title_of(curve.digit, functions) + "; ";
        }
        return text + std::format("x from {} to {}, y from {} to {}", number_text(window_.x_min),
                                  number_text(window_.x_max), number_text(window_.y_min),
                                  number_text(window_.y_max));
    }

    // The legend above the plot: one definition after the other, in as many lines as it takes.
    // Moves the plot down if it is more than one.
    std::string legend_text(const Graph& graph, const expr::Functions& functions) {
        std::string text;
        double x = left_;
        double y = kLegendTop;
        for (const Curve& curve : graph.curves) {
            if (curve.error) continue;
            const std::string title = title_of(curve.digit, functions);
            const double width = kLegendKey + 8 + width_of(title);
            if (x > left_ && x + width > left_ + kPlot) {
                x = left_;
                y += kLegendLine;
            }
            text += std::format(
                "<path d=\"M{0},{1} L{2},{1}\" {3}/>\n"
                "<text x=\"{4}\" y=\"{5}\" fill=\"{6}\">{7}</text>\n",
                pixels(x), pixels(y), pixels(x + kLegendKey), stroke_of(curve.digit),
                pixels(x + kLegendKey + 8), pixels(y + 4.5), kTextColor, escaped(title));
            x += width + 24;
        }
        top_ = y + 28;
        return text;
    }

    void add_line(double x1, double y1, double x2, double y2, std::string_view color,
                  std::string_view width) {
        text_ += std::format(
            "<line x1=\"{}\" y1=\"{}\" x2=\"{}\" y2=\"{}\" stroke=\"{}\" stroke-width=\"{}\"/>\n",
            pixels(x1), pixels(y1), pixels(x2), pixels(y2), color, width);
    }

    void add_number(double x, double y, std::string_view anchor, double value) {
        text_ += std::format("<text x=\"{}\" y=\"{}\" text-anchor=\"{}\" fill=\"{}\">{}</text>\n",
                             pixels(x), pixels(y), anchor, kNumberColor, number_text(value));
    }

    void add_grid() {
        const double right = left_ + kPlot;
        const double bottom = top_ + kPlot;
        for (const double x : x_numbers_) {
            add_line(column(x), top_, column(x), bottom, kGridColor, "1");
        }
        for (const double y : y_numbers_) add_line(left_, row(y), right, row(y), kGridColor, "1");
        text_ += std::format(
            "<rect x=\"{}\" y=\"{}\" width=\"{}\" height=\"{}\" fill=\"none\" stroke=\"{}\"/>\n",
            pixels(left_), pixels(top_), pixels(kPlot), pixels(kPlot), kGridColor);
        // The axes, where they are in the window. They are darker than the grid.
        if (window_.x_min <= 0 && 0 <= window_.x_max) {
            add_line(column(0), top_, column(0), bottom, kAxisColor, "1.5");
        }
        if (window_.y_min <= 0 && 0 <= window_.y_max) {
            add_line(left_, row(0), right, row(0), kAxisColor, "1.5");
        }
        // Long numbers under the plot would run into each other: then only every second one, or
        // every third.
        const double space =
            x_numbers_.size() < 2 ? kPlot : column(x_numbers_[1]) - column(x_numbers_[0]);
        const auto every = static_cast<std::size_t>(std::ceil((widest_x_number_ + 6) / space));
        for (std::size_t i = 0; i < x_numbers_.size(); i += std::max<std::size_t>(every, 1)) {
            add_number(column(x_numbers_[i]), bottom + 20, "middle", x_numbers_[i]);
        }
        for (const double y : y_numbers_) add_number(left_ - 8, row(y) + 4.5, "end", y);
    }

    void add_curve(const Curve& curve) {
        std::string path;
        for (const Piece& piece : curve.pieces) {
            if (piece.front() == piece.back() && piece.size() == 2) {  // a point on its own
                text_ += std::format("<circle cx=\"{}\" cy=\"{}\" r=\"3\" fill=\"{}\"/>\n",
                                     pixels(column(piece[0].x)), pixels(row(piece[0].y)),
                                     color_of(curve.digit));
                continue;
            }
            for (std::size_t i = 0; i < piece.size(); ++i) {
                path += std::format("{}{},{}",
                                    i > 0          ? " L"
                                    : path.empty() ? "M"
                                                   : " M",
                                    pixels(column(piece[i].x)), pixels(row(piece[i].y)));
            }
        }
        if (path.empty()) return;
        text_ += std::format("<path id=\"{}\" d=\"{}\" {}/>\n", expr::function_name(curve.digit),
                             path, stroke_of(curve.digit));
    }

    // Writes the function's name next to its curve: as far to the right as there is a place that
    // no other name has taken.
    void add_name(const Curve& curve) {
        constexpr double kWidth = 18;
        constexpr double kHeight = 14;
        for (auto piece = curve.pieces.rbegin(); piece != curve.pieces.rend(); ++piece) {
            for (auto point = piece->rbegin(); point != piece->rend(); ++point) {
                // Left of the point and above it, but always inside the plot.
                const double right = std::max(column(point->x) - 8, left_ + kWidth + 6);
                const double bottom =
                    std::clamp(row(point->y) - 8, top_ + kHeight + 4, top_ + kPlot - 6);
                const Box box{right - kWidth, bottom - kHeight, right, bottom};
                const auto taken = [&box](const Box& other) { return box.is_near(other); };
                if (std::ranges::any_of(names_, taken)) continue;
                names_.push_back(box);
                text_ += std::format(
                    "<text x=\"{}\" y=\"{}\" text-anchor=\"end\" font-weight=\"600\" fill=\"{}\" "
                    "stroke=\"#ffffff\" stroke-width=\"4\" paint-order=\"stroke\">{}</text>\n",
                    pixels(right), pixels(bottom), kTextColor, expr::function_name(curve.digit));
                return;
            }
        }
    }

    Window window_;
    std::vector<double> x_numbers_;
    std::vector<double> y_numbers_;
    double left_ = kMarginLeft;  // where the plot starts
    double top_ = 0;
    double widest_x_number_ = 0;
    std::vector<Box> names_;  // the places that names have taken
    std::string text_;
};

}  // namespace

std::string svg_text(const Graph& graph, const expr::Functions& functions) {
    return Picture(graph, functions).text();
}

}  // namespace calc::graph

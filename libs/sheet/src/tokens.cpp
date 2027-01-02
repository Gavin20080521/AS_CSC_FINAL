// The first half of the reader: cuts a line into tokens, and makes the many ways to write the
// same character one.
#include <algorithm>
#include <cstddef>
#include <format>
#include <optional>
#include <span>
#include <utility>

#include "calc/expr/number.hpp"
#include "calc/expr/utf8.hpp"
#include "calc/sheet/reader.hpp"

namespace calc::sheet {
namespace {

// One character of a line.
struct Character {
    char32_t code = 0;         // a plain one: ( for （
    std::string_view typed{};  // as it is in the line
    bool raised = false;       // true for the 2 of x², whose code is 2
    std::size_t at = 0;        // where it is in the line, in bytes
};

bool is_digit(char32_t c) { return c >= U'0' && c <= U'9'; }

// The letters that names can have: A to Z, and those of other alphabets, such as θ, é and 角.
bool is_letter(char32_t c) {
    const auto within = [c](char32_t first, char32_t last) { return c >= first && c <= last; };
    if (within(U'a', U'z') || within(U'A', U'Z')) return true;
    if (within(0xC0, 0x24F)) return c != 0xD7 && c != 0xF7;  // Latin, without × and ÷
    if (within(0x386, 0x3FF)) return c != 0x387;             // Greek, without its raised dot
    return within(0x400, 0x4FF) || within(0x3040, 0x30FF) || within(0x4E00, 0x9FFF);
}

// Characters that mean the same as a plain one. The full-width ones, which input methods for
// Chinese type, are handled in plain_character().
constexpr std::pair<char32_t, char32_t> kSameMeaning[] = {
    {0x3002, U'.'},  // 。
    {0x3001, U','},  // 、
    {0x2212, U'-'},  // − the minus sign
    {0x2013, U'-'},  // – and —, which "smart dashes" make
    {0x2014, U'-'},
    {0x00D7, U'*'},  // ×
    {0x00B7, U'*'},  // · and the other dots
    {0x22C5, U'*'},
    {0x2219, U'*'},
    {0x2022, U'*'},  // • which ⌥8 types on a Mac
    {0x00F7, U'/'},  // ÷
    {0x2215, U'/'},
    {0x2044, U'/'},
    {0x2223, U'|'},
    {0x2032, U'\''},  // ′ and the quotes that
                      // "smart quotes" make
    {0x2018, U'\''},
    {0x2019, U'\''},
    {0x2033, U'"'},
    {0x201C, U'"'},
    {0x201D, U'"'},
    {0x223C, U'~'},  // ∼, and the 〜 of Japanese
    {0x301C, U'~'},
    {0x2A7D, 0x2264},  // ⩽ and ⩾, slanted ≤ and ≥
    {0x2A7E, 0x2265},
    {0x22EF, 0x2026},  // ⋯
    {0x3010, U'['},    // 【 and 】
    {0x3011, U']'},
    {0x00BA, 0x00B0},  // º and ˚, which look like ° and are next to it on a Mac's keyboard
    {0x02DA, 0x00B0},
    {0x00B5, 0x03BC},  // µ, ∆ and Ω, signs that look like Greek letters: ⌥M and ⌥J type them
    {0x2206, 0x0394},
    {0x2126, 0x03A9},
    {0x03D1, 0x03B8},  // ϑ, ϕ and ϵ, other shapes of θ, φ and ε
    {0x03D5, 0x03C6},
    {0x03F5, 0x03B5},
};

// Fractions that are one character, such as the ½ that Word makes of 1/2.
struct Fraction {
    char32_t code;
    char over;
    char under;
};
constexpr Fraction kFractions[] = {
    {0x00BD, '1', '2'}, {0x00BC, '1', '4'}, {0x00BE, '3', '4'}, {0x2153, '1', '3'},
    {0x2154, '2', '3'}, {0x2155, '1', '5'}, {0x2156, '2', '5'}, {0x2157, '3', '5'},
    {0x2158, '4', '5'}, {0x2159, '1', '6'}, {0x215A, '5', '6'}, {0x215B, '1', '8'},
    {0x215C, '3', '8'}, {0x215D, '5', '8'}, {0x215E, '7', '8'},
};

const Fraction* fraction_of(char32_t c) {
    const auto* fraction = std::ranges::find(kFractions, c, &Fraction::code);
    return fraction == std::end(kFractions) ? nullptr : fraction;
}

// Raised characters, as in x² and 10⁻³, and the one of a transposed matrix, Aᵀ.
constexpr std::pair<char32_t, char32_t> kRaised[] = {
    {0x2070, U'0'}, {0x00B9, U'1'}, {0x00B2, U'2'}, {0x00B3, U'3'}, {0x2074, U'4'},
    {0x2075, U'5'}, {0x2076, U'6'}, {0x2077, U'7'}, {0x2078, U'8'}, {0x2079, U'9'},
    {0x207A, U'+'}, {0x207B, U'-'}, {0x207F, U'n'}, {0x02E3, U'x'}, {0x1D40, U'T'},
};

bool is_space(char32_t c) {
    return c == U' ' || c == U'\t' || c == 0xA0 || (c >= 0x2000 && c <= 0x200B) || c == 0x202F ||
           c == 0x205F || c == 0x3000 || c == 0xFEFF;
}

char32_t plain_character(char32_t c) {
    if (c >= 0xFF01 && c <= 0xFF5E) c -= 0xFEE0;            // （ ） ＝ ２ ｘ and the like
    if (c >= 0x2080 && c <= 0x2089) c = c - 0x2080 + U'0';  // the ₀ of v₀
    const auto* same = std::ranges::find(kSameMeaning, c, &std::pair<char32_t, char32_t>::first);
    return same == std::end(kSameMeaning) ? c : same->second;
}

// A letter as names have it: x for ｘ, and the Greek μ for the µ of a Mac's keyboard.
std::string letter_of(const Character& c) {
    if (c.code < 0x80) return std::string(1, static_cast<char>(c.code));
    if (c.code >= 0x800) return std::string(c.typed);
    return {static_cast<char>(0xC0 | (c.code >> 6)), static_cast<char>(0x80 | (c.code & 0x3F))};
}

// The characters of a line, with a 0 in the place of any number of spaces.
std::vector<Character> characters_of(std::string_view line) {
    std::vector<Character> characters;
    for (std::size_t i = 0; i < line.size();) {
        const expr::Utf8Char c = expr::decode_utf8(line, i);
        const std::string_view typed = line.substr(i, c.length);
        const std::size_t at = i;
        i += c.length;
        if (is_space(c.code_point)) {
            if (!characters.empty() && characters.back().code != 0) {
                characters.push_back({0, typed, false, at});
            }
            continue;
        }
        const auto* raised =
            std::ranges::find(kRaised, c.code_point, &std::pair<char32_t, char32_t>::first);
        if (raised != std::end(kRaised)) {
            characters.push_back({raised->second, typed, true, at});
        } else {
            characters.push_back({plain_character(c.code_point), typed, false, at});
        }
    }
    return characters;
}

constexpr char32_t kDots = 0x2026;  // …

std::optional<TokenKind> sign_kind(char32_t c) {
    switch (c) {
        case U'+':
            return TokenKind::Plus;
        case U'-':
            return TokenKind::Minus;
        case U'*':
            return TokenKind::Times;
        case U'/':
            return TokenKind::Divide;
        case U'^':
            return TokenKind::Caret;
        case U'(':
            return TokenKind::Open;
        case U')':
            return TokenKind::Close;
        case U',':
            return TokenKind::Comma;
        case U'|':
            return TokenKind::Bar;
        case U'\'':
            return TokenKind::Prime;
        case U'=':
            return TokenKind::Equals;
        case U'~':
            return TokenKind::Tilde;
        case U'!':
            return TokenKind::Factorial;
        case U'[':
        case U'{':
            return TokenKind::OpenBracket;
        case U']':
        case U'}':
            return TokenKind::CloseBracket;
        case U';':
            return TokenKind::Semicolon;
        case kDots:
            return TokenKind::Dots;
        default:
            return std::nullopt;
    }
}

constexpr char32_t kSquareRoot = 0x221A;  // √
constexpr char32_t kCubeRoot = 0x221B;    // ∛

constexpr char32_t kLessEqual = 0x2264;     // ≤
constexpr char32_t kGreaterEqual = 0x2265;  // ≥
constexpr char32_t kIntegral = 0x222B;      // ∫
constexpr char32_t kDegree = 0x00B0;        // °

// What later steps of docs/07-mac-app.md will give a meaning.
constexpr std::u32string_view kLater = U"%≠∞∑∏";

class Tokenizer {
  public:
    // `to_the_end` says whether to go on after a problem.
    Tokenizer(std::string_view line, bool to_the_end, std::span<const std::size_t> cuts = {})
        : characters_(characters_of(line)),
          size_(line.size()),
          to_the_end_(to_the_end),
          cuts_(cuts) {}

    Tokens tokens() {
        Tokens all;
        while (next_ < characters_.size() && (to_the_end_ || !all.problem)) {
            const std::size_t first_token = tokens_.size();
            const std::size_t first = next_;
            std::optional<Problem> problem = read_token();
            if (!all.problem) all.problem = std::move(problem);
            // The tokens of one character, such as the ^ ( 2 ) of ², are all where it is.
            const Character& last = characters_[next_ - 1];
            for (std::size_t k = first_token; k < tokens_.size(); ++k) {
                tokens_[k].from = characters_[first].at;
                tokens_[k].to = last.at + last.typed.size();
            }
            if (first_token < tokens_.size() && first > 0) {
                tokens_[first_token].space = characters_[first - 1].code == 0;
            }
        }
        add(TokenKind::End);
        tokens_.back().from = tokens_.back().to = size_;
        join_chi_squared();
        all.tokens = std::move(tokens_);
        return all;
    }

  private:
    // The character `ahead` places after the next one, or 0 after the last one.
    char32_t peek(std::size_t ahead = 0) const {
        return next_ + ahead < characters_.size() ? characters_[next_ + ahead].code : 0;
    }
    bool raised() const { return next_ < characters_.size() && characters_[next_].raised; }
    // Whether a new name begins with the next character.
    bool is_cut() const {
        return next_ < characters_.size() && std::ranges::contains(cuts_, characters_[next_].at);
    }

    void add(TokenKind kind, std::string text = {}, double value = 0) {
        tokens_.push_back({kind, std::move(text), value});
    }

    // What is wrong with the characters from `first` up to the next one.
    Problem problem_from(std::size_t first, std::string message, std::string instead = {}) const {
        const Character& last = characters_[next_ - 1];
        return {.message = std::move(message),
                .from = characters_[first].at,
                .to = last.at + last.typed.size(),
                .instead = std::move(instead)};
    }

    // Reads the next token. Returns what is wrong, if something is.
    std::optional<Problem> read_token() {
        const char32_t c = peek();
        if (raised()) return read_raised();
        if (const std::size_t points = dots()) {
            next_ += points;
            add(TokenKind::Dots);
            return std::nullopt;
        }
        if (is_digit(c) || (c == U'.' && is_digit(peek(1)))) return read_number();
        if (is_letter(c)) {
            read_word();
            return std::nullopt;
        }
        if (fraction_of(c)) {
            read_fraction();
            return std::nullopt;
        }
        const std::string_view typed = characters_[next_].typed;
        const std::size_t first = next_++;
        if (c == 0) return std::nullopt;  // a space
        if (c == U'(' || c == U'[' || c == U'{') open_.push_back(c != U'(');
        if ((c == U')' || c == U']' || c == U'}') && !open_.empty()) open_.pop_back();
        while (c == kDots && peek() == kDots) ++next_;  // ……, as input methods for Chinese type it
        if (c == U'*' && peek() == U'*') {              // 2**3, as in Python
            ++next_;
            add(TokenKind::Caret);
        } else if ((c == U'<' || c == U'>') && peek() == U'=') {  // <= and >=
            ++next_;
            add(c == U'<' ? TokenKind::LessEqual : TokenKind::GreaterEqual);
        } else if (c == U'<' || c == U'>' || c == kLessEqual || c == kGreaterEqual) {
            add(c == U'<'         ? TokenKind::Less
                : c == U'>'       ? TokenKind::Greater
                : c == kLessEqual ? TokenKind::LessEqual
                                  : TokenKind::GreaterEqual);
        } else if (c == U'=' && first > 0 && characters_[first - 1].code == U'=') {
            add(TokenKind::Equals, std::string(characters_[first - 1].typed));
        } else if (c == U';' && (open_.empty() || !open_.back())) {
            add(TokenKind::Comma);  // 2x + y = 5; x - y = 1 and root(8; 3)
        } else if (const std::optional<TokenKind> kind = sign_kind(c)) {
            add(*kind);
        } else if (c == U'"') {  // f''(x)
            add(TokenKind::Prime);
            add(TokenKind::Prime);
        } else if (c == kSquareRoot || c == kCubeRoot) {
            add(TokenKind::Root, c == kSquareRoot ? "sqrt" : "cbrt");
        } else if (c == kIntegral) {
            add(TokenKind::Integral, "int");
        } else if (c == kDegree) {
            add(TokenKind::Degree);
        } else {
            if (to_the_end_) add(TokenKind::Unknown, std::string(typed));
            return problem_with_sign(c, first);
        }
        return std::nullopt;
    }

    // How many points are next that mean "and so on", as in [1...10]. Two of them also do in a
    // list, but 1..5 is otherwise a number with a point too many.
    std::size_t dots() const {
        std::size_t points = 0;
        while (points < 3 && peek(points) == U'.' && !characters_[next_ + points].raised) ++points;
        const bool in_list = std::ranges::contains(open_, true);
        return points == 3 || (points == 2 && in_list) ? points : 0;
    }

    // Whether a number, a name or a ( is next. Spaces do not count.
    bool operand_is_next() const {
        std::size_t k = next_;
        while (k < characters_.size() && characters_[k].code == 0) ++k;
        if (k == characters_.size()) return false;
        const char32_t c = characters_[k].code;
        return is_digit(c) || is_letter(c) || c == U'(' || c == U'.';
    }

    // A sign without a meaning, the character `first`, which was just read.
    Problem problem_with_sign(char32_t c, std::size_t first) const {
        if (c == U'.') {  // a number can start with it
            Problem problem = problem_from(first, "A point needs a digit next to it");
            problem.unfinished = problem.can_wait = next_ == characters_.size();
            return problem;
        }
        if (c == U':' && !tokens_.empty() && operand_is_next()) {  // 3:4
            return problem_from(first, "A division is written with /", "/");
        }
        const std::string_view typed = characters_[first].typed;
        std::string message = std::format(
            "{} {}", typed, kLater.contains(c) ? "cannot be used yet" : "has no meaning here");
        Problem problem = problem_from(first, std::move(message));
        const bool percent = c == U'%' && !tokens_.empty() &&
                             tokens_.back().kind == TokenKind::Number &&
                             !tokens_.back().text.contains('e') && !operand_is_next();
        if (percent) {  // 15% is 0.15, but 5 % 2 is something else
            problem.from = tokens_.back().from;
            problem.instead = hundredth(tokens_.back().text);
        }
        return problem;
    }

    // "0.15" for "15", and "0.0825" for "8.25".
    static std::string hundredth(std::string_view digits) {
        const std::size_t point = std::min(digits.find('.'), digits.size());
        std::string whole(digits.substr(0, point));
        if (whole.size() < 3) whole.insert(0, 3 - whole.size(), '0');
        std::string result =
            whole.substr(0, whole.size() - 2) + "." + whole.substr(whole.size() - 2);
        if (point < digits.size()) result += digits.substr(point + 1);
        result.erase(0, std::min(result.find_first_not_of('0'), result.find('.') - 1));
        result.erase(result.find_last_not_of('0') + 1);
        if (result.ends_with('.')) result.pop_back();
        return result;
    }

    // 12, 2.5, .5, 2. or 2.5e-3.
    std::optional<Problem> read_number() {
        const std::size_t first = next_;
        std::string text;
        const auto take = [&] { text += static_cast<char>(characters_[next_++].code); };
        const auto take_digits = [&] {
            while (is_digit(peek()) && !raised()) take();
        };
        take_digits();
        int points = 0;
        while (peek() == U'.' && dots() == 0) {
            ++points;
            take();
            take_digits();
        }
        if (points > 1) {
            if (to_the_end_) add(TokenKind::Number, text);
            return problem_from(first, std::format("{} has too many points", text));
        }
        if (points == 0 && fraction_of(peek()) && expr::parse_exact(text)) {
            read_fraction(text);
            return std::nullopt;
        }
        // An e is an exponent only if digits follow it: 2e5 and 2e-3 are numbers, but 2e^x is 2
        // times e^x, and 2e is 2 times e.
        const bool sign = peek(1) == U'+' || peek(1) == U'-';
        if ((peek() == U'e' || peek() == U'E') && is_digit(peek(sign ? 2 : 1)) && !is_cut()) {
            take();
            text.back() = 'e';
            if (sign) take();
            take_digits();
        }
        return add_number(text, first);
    }

    // ½ is (1/2), and 2½ is (2 + 1/2).
    void read_fraction(const std::string& whole = {}) {
        const Fraction& fraction = *fraction_of(peek());
        ++next_;
        add(TokenKind::Open);
        if (!whole.empty()) {
            add(TokenKind::Number, whole, *expr::parse_exact(whole));
            add(TokenKind::Plus);
        }
        add(TokenKind::Number, std::string(1, fraction.over), fraction.over - '0');
        add(TokenKind::Divide);
        add(TokenKind::Number, std::string(1, fraction.under), fraction.under - '0');
        add(TokenKind::Close);
    }

    // The number that was read from the character `first` on.
    std::optional<Problem> add_number(const std::string& digits, std::size_t first) {
        const std::optional<double> value = expr::parse_exact(digits);
        const std::string_view before_e = std::string_view(digits).substr(0, digits.find('e'));
        const bool too_small =
            value == 0 && before_e.find_first_of("123456789") != std::string_view::npos;
        if (to_the_end_ || (value && !too_small)) {
            add(TokenKind::Number, digits, value.value_or(0));
        }
        if (!value) return problem_from(first, std::format("{} is too large", digits));
        if (too_small) return problem_from(first, std::format("{} is too small", digits));
        return std::nullopt;
    }

    // Letters, then letters, digits and _: radius, v0, v_max. v_0 is v0, which looks the same.
    void read_word() {
        std::string text;
        while ((is_letter(peek()) || is_digit(peek()) || peek() == U'_') && !raised() &&
               (text.empty() || !is_cut())) {
            text += letter_of(characters_[next_++]);
        }
        const std::size_t line = text.find('_');
        if (line != std::string::npos && line + 1 < text.size() &&
            text.find_first_not_of("0123456789", line + 1) == std::string::npos) {
            text.erase(line, 1);
        }
        add(TokenKind::Word, std::move(text));
    }

    // Makes one word of the name in X ~ χ²(3) and X ~ chi^2(3), which is that of a distribution.
    void join_chi_squared() {
        const auto kind = [this](std::size_t k) {
            return k < tokens_.size() ? tokens_[k].kind : TokenKind::End;
        };
        for (std::size_t k = 1; k < tokens_.size(); ++k) {
            Token& name = tokens_[k];
            if (kind(k - 1) != TokenKind::Tilde || kind(k + 1) != TokenKind::Caret ||
                (name.text != "χ" && name.text != "chi" && name.text != "Chi")) {
                continue;
            }
            const bool raised = kind(k + 2) == TokenKind::Open;  // ² is ^(2)
            const std::size_t two = k + (raised ? 3 : 2);
            const std::size_t open = two + (raised ? 2 : 1);
            if (kind(two) != TokenKind::Number || tokens_[two].text != "2" ||
                kind(open - 1) != (raised ? TokenKind::Close : TokenKind::Number) ||
                kind(open) != TokenKind::Open) {
                continue;
            }
            name.text = "chi2";
            name.to = tokens_[open - 1].to;
            tokens_.erase(tokens_.begin() + static_cast<std::ptrdiff_t>(k) + 1,
                          tokens_.begin() + static_cast<std::ptrdiff_t>(open));
        }
    }

    // The ² of x² is ^(2), and the ⁻³ of 10⁻³ is ^(-3).
    std::optional<Problem> read_raised() {
        add(TokenKind::Caret);
        add(TokenKind::Open);
        while (raised()) {
            const std::size_t first = next_;
            std::string digits;
            while (raised() && is_digit(peek()))
                digits += static_cast<char>(characters_[next_++].code);
            if (!digits.empty()) {
                if (std::optional<Problem> problem = add_number(digits, first)) return problem;
                continue;
            }
            const char32_t c = characters_[next_++].code;
            if (const std::optional<TokenKind> kind = sign_kind(c)) {
                add(*kind);
            } else {
                add(TokenKind::Word, std::string(1, static_cast<char>(c)));
            }
        }
        add(TokenKind::Close);
        return std::nullopt;
    }

    std::vector<Character> characters_;
    std::size_t size_;  // of the line, in bytes
    bool to_the_end_;
    std::span<const std::size_t> cuts_;
    std::size_t next_ = 0;      // index of the next character to read
    std::vector<bool> open_{};  // the ( and [ that are open, with true for a [
    std::vector<Token> tokens_;
};

}  // namespace

Tokens tokenize(std::string_view line) { return Tokenizer(line, false).tokens(); }

std::vector<Token> all_tokens(std::string_view line, std::span<const std::size_t> cuts) {
    return std::move(Tokenizer(line, true, cuts).tokens().tokens);
}

bool is_comparison(TokenKind kind) {
    return kind == TokenKind::Less || kind == TokenKind::LessEqual || kind == TokenKind::Greater ||
           kind == TokenKind::GreaterEqual;
}

}  // namespace calc::sheet

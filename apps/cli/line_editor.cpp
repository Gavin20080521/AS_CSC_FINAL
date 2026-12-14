#include "line_editor.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <span>

#include "calc/expr/ans.hpp"

namespace calc::cli {
namespace {

// Escape sequences longer than this are dropped whole: no key needs more than a few bytes.
constexpr std::size_t kMaxSequence = 16;

struct Range {
    char32_t first;
    char32_t last;
};

// Marks that combine with the character before them, and invisible characters.
constexpr Range kZeroWidth[] = {
    {0x0300, 0x036F},  // accents and other marks, such as the one in e followed by U+0301
    {0x1AB0, 0x1AFF},  // more combining marks
    {0x1DC0, 0x1DFF},  // and more
    {0x200B, 0x200F},  // zero width space, zero width joiners, direction marks
    {0x20D0, 0x20FF},  // combining marks for symbols
    {0xFE00, 0xFE0F},  // variation selectors
    {0xFE20, 0xFE2F},  // combining half marks
};

// Characters that Unicode's East Asian Width calls Wide or Fullwidth, and most emoji.
constexpr Range kWide[] = {
    {0x1100, 0x115F},    // Hangul Jamo
    {0x2E80, 0x303E},    // CJK radicals and punctuation, such as the full stop U+3002
    {0x3041, 0x33FF},    // Hiragana, Katakana and other CJK symbols
    {0x3400, 0x4DBF},    // CJK ideographs, extension A
    {0x4E00, 0x9FFF},    // CJK ideographs: most Chinese characters
    {0xA000, 0xA4CF},    // Yi
    {0xAC00, 0xD7A3},    // Hangul syllables
    {0xF900, 0xFAFF},    // CJK compatibility ideographs
    {0xFE30, 0xFE4F},    // CJK compatibility forms
    {0xFF00, 0xFF60},    // full-width forms, such as the parenthesis U+FF08 and the plus U+FF0B
    {0xFFE0, 0xFFE6},    // full-width signs, such as the yen sign U+FFE5
    {0x1F300, 0x1F64F},  // emoji
    {0x1F900, 0x1F9FF},  // more emoji
    {0x20000, 0x2FFFD},  // CJK ideographs, extension B and later
    {0x30000, 0x3FFFD},
};

bool in_ranges(std::span<const Range> ranges, char32_t c) {
    return std::ranges::any_of(
        ranges, [c](const Range& range) { return c >= range.first && c <= range.last; });
}

// The second, third or fourth byte of a UTF-8 character (binary 10xxxxxx).
bool is_continuation(char byte) { return (static_cast<unsigned char>(byte) & 0xC0) == 0x80; }

Key key(Key::Kind kind) { return Key{kind, ""}; }

// The key for ESC [ <parameters> <final byte>, or for ESC O <final byte> (no parameters).
// Terminals send these for the arrow keys, Home, End and Delete.
std::optional<Key> sequence_key(std::string_view parameters, char final_byte) {
    if (parameters.empty()) {
        switch (final_byte) {
            case 'A':
                return key(Key::Kind::Up);
            case 'B':
                return key(Key::Kind::Down);
            case 'C':
                return key(Key::Kind::Right);
            case 'D':
                return key(Key::Kind::Left);
            case 'H':
                return key(Key::Kind::Home);
            case 'F':
                return key(Key::Kind::End);
            default:
                return std::nullopt;
        }
    }
    if (final_byte == '~') {
        if (parameters == "1" || parameters == "7") return key(Key::Kind::Home);
        if (parameters == "4" || parameters == "8") return key(Key::Kind::End);
        if (parameters == "3") return key(Key::Kind::Delete);
    }
    // Another key (such as Insert, ESC [ 2 ~), or a key with Shift, Ctrl or Alt held down
    // (such as Ctrl-Left, ESC [ 1 ; 5 D): ignored.
    return std::nullopt;
}

}  // namespace

// ---- Characters ----

std::size_t utf8_length(unsigned char first_byte) {
    if (first_byte < 0x80) return 1;
    if (first_byte >= 0xC2 && first_byte <= 0xDF) return 2;
    if (first_byte >= 0xE0 && first_byte <= 0xEF) return 3;
    if (first_byte >= 0xF0 && first_byte <= 0xF4) return 4;
    return 0;  // a continuation byte, or a byte that UTF-8 never uses
}

Utf8Char decode_utf8(std::string_view text, std::size_t i) {
    constexpr Utf8Char kInvalid{0xFFFD, 1};
    const auto first = static_cast<unsigned char>(text[i]);
    const std::size_t length = utf8_length(first);
    if (length == 0 || i + length > text.size()) return kInvalid;
    if (length == 1) return {first, 1};
    // The first byte holds the top 5, 4 or 3 bits of the code point; each other byte, 6 more.
    auto code_point = static_cast<char32_t>(first & (0x7Fu >> length));
    for (std::size_t k = 1; k < length; ++k) {
        if (!is_continuation(text[i + k])) return kInvalid;
        code_point = (code_point << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3Fu);
    }
    // A longer form than the code point needs (such as E0 80 80 for U+0000), a UTF-16
    // surrogate, or a code point beyond U+10FFFF: not valid.
    if ((length == 3 && code_point < 0x800) || (length == 4 && code_point < 0x10000) ||
        (code_point >= 0xD800 && code_point <= 0xDFFF) || code_point > 0x10FFFF) {
        return kInvalid;
    }
    return {code_point, length};
}

int char_width(char32_t c) {
    if (in_ranges(kZeroWidth, c)) return 0;
    if (in_ranges(kWide, c)) return 2;
    return 1;
}

std::size_t next_boundary(std::string_view text, std::size_t i) {
    if (i >= text.size()) return text.size();
    i += decode_utf8(text, i).length;
    while (i < text.size()) {  // and the zero-width marks after the character
        const Utf8Char c = decode_utf8(text, i);
        if (char_width(c.code_point) != 0) break;
        i += c.length;
    }
    return i;
}

std::size_t previous_boundary(std::string_view text, std::size_t i) {
    while (i > 0) {
        do {
            --i;
        } while (i > 0 && is_continuation(text[i]));  // back to the first byte of a character
        // A zero-width mark belongs to the character before it: keep going back.
        if (char_width(decode_utf8(text, i).code_point) != 0) break;
    }
    return i;
}

// ---- Keys ----

std::optional<Key> KeyDecoder::add(char byte) {
    const auto b = static_cast<unsigned char>(byte);
    switch (state_) {
        case State::Ground:
            return ground(b);
        case State::Escape:
            if (b == '[') {
                state_ = State::Csi;
                pending_.clear();
                too_long_ = false;
                return std::nullopt;
            }
            if (b == 'O') {
                state_ = State::Ss3;
                return std::nullopt;
            }
            if (b == 0x1B) return std::nullopt;  // ESC ESC: the first one is dropped
            state_ = State::Ground;
            // Alt and a key, which terminals send as ESC and the key: both are ignored.
            if (b >= 0x20 && b < 0x7F) return std::nullopt;
            return ground(b);  // Esc on its own, then a key such as Enter
        case State::Csi:
            if (b >= 0x20 && b <= 0x3F) {  // a parameter, such as the 3 in ESC [ 3 ~
                if (pending_.size() < kMaxSequence) {
                    pending_ += byte;
                } else {
                    too_long_ = true;
                }
                return std::nullopt;
            }
            state_ = State::Ground;
            if (b >= 0x40 && b <= 0x7E) {  // the last byte of the sequence
                if (too_long_) return std::nullopt;
                return sequence_key(pending_, byte);
            }
            return ground(b);  // not part of a sequence: the sequence is dropped, the byte kept
        case State::Ss3:
            state_ = State::Ground;
            if (b >= 0x40 && b <= 0x7E) return sequence_key({}, byte);
            return ground(b);
        case State::Utf8: {
            if (!is_continuation(byte)) {  // the character was cut short: it is dropped
                state_ = State::Ground;
                return ground(b);
            }
            pending_ += byte;
            if (pending_.size() < length_) return std::nullopt;
            state_ = State::Ground;
            const Utf8Char c = decode_utf8(pending_, 0);
            // Not valid UTF-8, or a C1 control character (U+0080 to U+009F): dropped.
            if (c.length != pending_.size() || c.code_point <= 0x9F) return std::nullopt;
            return Key{Key::Kind::Character, pending_};
        }
    }
    return std::nullopt;
}

std::optional<Key> KeyDecoder::ground(unsigned char byte) {
    switch (byte) {
        case '\r':  // Enter in raw mode
        case '\n':
            return key(Key::Kind::Enter);
        case 0x7F:  // Backspace
        case 0x08:  // Ctrl-H, which some terminals send for Backspace
            return key(Key::Kind::Backspace);
        case 0x01:
            return key(Key::Kind::Home);  // Ctrl-A
        case 0x05:
            return key(Key::Kind::End);  // Ctrl-E
        case 0x03:
            return key(Key::Kind::CtrlC);
        case 0x04:
            return key(Key::Kind::CtrlD);
        case '\t':
            return key(Key::Kind::Tab);
        case 0x1B:  // ESC: the start of a key such as Left, or the Esc key
            state_ = State::Escape;
            return std::nullopt;
        default:
            break;
    }
    if (byte < 0x20) return std::nullopt;  // another control key, such as Ctrl-Z: ignored
    if (byte < 0x80) return Key{Key::Kind::Character, std::string(1, static_cast<char>(byte))};
    length_ = utf8_length(byte);
    if (length_ == 0) return std::nullopt;  // cannot start a UTF-8 character: dropped
    state_ = State::Utf8;
    pending_.assign(1, static_cast<char>(byte));
    return std::nullopt;
}

void KeyDecoder::give_up() {
    state_ = State::Ground;
    pending_.clear();
}

// ---- The line ----

LineEditor::LineEditor(std::vector<std::string> history, std::size_t limit)
    : limit_(limit), history_(std::move(history)) {
    if (history_.size() > kMaxRecalledLines) {
        history_.erase(history_.begin(),
                       history_.end() - static_cast<std::ptrdiff_t>(kMaxRecalledLines));
    }
    new_line();
}

void LineEditor::new_line() {
    text_.clear();
    cursor_ = 0;
    refused_ = 0;
    bell_ = false;
    index_ = history_.size();
    drafts_.clear();
}

LineEditor::Outcome LineEditor::press(const Key& key) {
    switch (key.kind) {
        case Key::Kind::Character: {
            // S7, as on a TI-84: an operator typed on an empty line goes on from Ans, which
            // appears at once, so the line shows what will be calculated: * gives "Ans*",
            // and > gives "Ans>", the start of "Ans>Frac" (step 11). The store arrow takes
            // two keys: > typed after a - that is alone on the line gives "Ans->" (step 9).
            // A line with anything else in it, even a space, is left as it is.
            const bool only_a_start = text_.empty() || (text_ == "-" && cursor_ == 1);
            if (only_a_start && expr::needs_ans(text_ + key.text)) {
                const std::size_t typed = cursor_;  // the - typed before, if there is one
                cursor_ = 0;
                insert("Ans");
                cursor_ += typed;
            }
            insert(key.text);
            break;
        }
        case Key::Kind::Tab:
            insert(" ");  // a space means the same between tokens (R2) and needs no tab stops
            break;
        case Key::Kind::Left:
            cursor_ = previous_boundary(text_, cursor_);
            break;
        case Key::Kind::Right:
            cursor_ = next_boundary(text_, cursor_);
            break;
        case Key::Kind::Home:
            cursor_ = 0;
            break;
        case Key::Kind::End:
            cursor_ = text_.size();
            break;
        case Key::Kind::Backspace:
            erase(previous_boundary(text_, cursor_), cursor_);
            break;
        case Key::Kind::Delete:
            erase(cursor_, next_boundary(text_, cursor_));
            break;
        case Key::Kind::Up:
            if (index_ > 0) recall(index_ - 1);
            break;
        case Key::Kind::Down:
            if (index_ < history_.size()) recall(index_ + 1);
            break;
        case Key::Kind::Enter:
            remember_line();
            return Outcome::Done;
        case Key::Kind::CtrlC:
            return Outcome::Cancelled;
        case Key::Kind::CtrlD:
            if (text_.empty()) return Outcome::EndOfInput;
            erase(cursor_, next_boundary(text_, cursor_));  // on a line with text: like Delete
            break;
    }
    return Outcome::Editing;
}

bool LineEditor::take_bell() {
    const bool bell = bell_;
    bell_ = false;
    return bell;
}

void LineEditor::insert(std::string_view character) {
    if (text_.size() + character.size() > limit_) {
        refused_ += character.size();  // still counted, so Enter reports the line as too long
        bell_ = true;
        return;
    }
    text_.insert(cursor_, character);
    cursor_ += character.size();
}

void LineEditor::erase(std::size_t begin, std::size_t end) {
    text_.erase(begin, end - begin);
    cursor_ = begin;
}

void LineEditor::recall(std::size_t index) {
    drafts_[index_] = Draft{text_, refused_};  // the line shown now, as it is
    index_ = index;
    if (const auto draft = drafts_.find(index); draft != drafts_.end()) {
        text_ = draft->second.text;
        refused_ = draft->second.refused;
    } else {
        text_ = index < history_.size() ? history_[index] : std::string();
        refused_ = 0;
    }
    cursor_ = text_.size();
}

void LineEditor::remember_line() {
    const bool blank = text_.find_first_not_of(' ') == std::string::npos;
    const bool too_long = line().length > limit_;
    const bool repeated = !history_.empty() && history_.back() == text_;
    if (blank || too_long || repeated) return;
    history_.push_back(text_);
    if (history_.size() > kMaxRecalledLines) history_.erase(history_.begin());
}

// ---- The screen ----

std::string LineDisplay::draw(std::string_view text, std::size_t cursor, int columns) {
    columns = std::max(columns, 2);  // at least room for one character 2 columns wide
    std::string out;
    // 1. Back to the start of the prompt, and erase from there to the end of the screen.
    //    (ESC [ n A moves the cursor up n rows; n must not be 0, which means 1.)
    if (cursor_row_ > 0) out += std::format("\x1b[{}A", cursor_row_);
    out += "\r\x1b[J";
    // 2. The prompt and the text. Work out where each character lands: one that does not fit
    //    on the row goes to the start of the next row, as the terminal does it.
    const std::string line = prompt_ + std::string(text);
    const std::size_t cursor_byte = prompt_.size() + cursor;
    int row = 0;
    int column = 0;
    int target_row = -1;  // where the cursor must go
    int target_column = 0;
    for (std::size_t i = 0; i < line.size();) {
        const Utf8Char c = decode_utf8(line, i);
        const int width = char_width(c.code_point);
        if (column + width > columns) {
            ++row;
            column = 0;
        }
        if (i == cursor_byte) {
            target_row = row;
            target_column = column;
        }
        column += width;
        i += c.length;
    }
    out += line;
    if (target_row < 0) {  // the cursor is after the last character
        if (column < columns) {
            target_row = row;
            target_column = column;
        } else {  // which filled its row: the cursor goes to the start of the next row
            target_row = row + 1;
            target_column = 0;
        }
    }
    // 3. The terminal's cursor is after the last character now. (After a character in the
    //    last column it stays on that row until the next character comes.) Move it into place.
    if (target_row > row) {
        out += "\r\n";
    } else if (target_row != row || target_column != column) {
        if (row > target_row) out += std::format("\x1b[{}A", row - target_row);
        out += '\r';
        if (target_column > 0) out += std::format("\x1b[{}C", target_column);  // n columns right
    }
    cursor_row_ = target_row;
    cursor_column_ = target_column;
    return out;
}

std::string LineDisplay::finish(std::string_view text, int columns, std::string_view mark) {
    std::string out = draw(text, text.size(), columns);
    out += mark;
    // Already at the start of an empty row if the line filled the row above.
    if (!mark.empty() || cursor_column_ != 0) out += "\r\n";
    cursor_row_ = 0;
    cursor_column_ = 0;
    return out;
}

std::string LineReader::start(int columns) {
    editor_.new_line();
    return display_.draw(editor_.text(), editor_.cursor(), columns);
}

LineReader::Result LineReader::feed(std::string_view bytes, int columns) {
    unread_.append(bytes);
    Result result;
    bool changed = false;  // whether the line must be drawn again
    std::size_t used = 0;
    while (used < unread_.size()) {
        const std::optional<Key> key = decoder_.add(unread_[used++]);
        if (!key) continue;
        const LineEditor::Outcome outcome = editor_.press(*key);
        if (outcome == LineEditor::Outcome::Editing) {
            changed = true;
            continue;
        }
        if (outcome == LineEditor::Outcome::Cancelled) {
            // Ctrl-C: the line stays on the screen with ^C after it, and a new one starts.
            result.output += display_.finish(editor_.text(), columns, "^C");
            editor_.new_line();
            result.output += display_.draw(editor_.text(), editor_.cursor(), columns);
            changed = false;
            continue;
        }
        // Enter, or Ctrl-D on an empty line. The bytes after it wait for the next line.
        result.output += display_.finish(editor_.text(), columns);
        result.status = outcome == LineEditor::Outcome::Done ? Status::Done : Status::EndOfInput;
        result.line = editor_.line();
        unread_.erase(0, used);
        return result;
    }
    unread_.clear();
    // Drawn once for all the keys read together, such as a paste.
    if (changed) result.output += display_.draw(editor_.text(), editor_.cursor(), columns);
    if (editor_.take_bell()) result.output += '\a';
    return result;
}

}  // namespace calc::cli

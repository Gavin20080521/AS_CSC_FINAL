// Runs the real calc in a pseudo-terminal and presses keys, as a person would in a terminal
// window, to check line editing (docs/05-development-plan.md, step 4: U4.1 to U4.6; step 8:
// Ans in front of an operator typed on an empty line; step 9: the same for ->; step 11: the
// same for >). A pseudo-terminal is what a terminal window gives a program, so calc sees a
// terminal and turns line editing on. What calc writes goes into a model of an 80 x 24
// screen (screen.hpp); each check waits at most 10 seconds for the screen to show what it
// should. Those seconds go on while the computer sleeps, so a check that is waiting when the
// computer goes to sleep fails.
//
//   Run 1: U4.1, U4.2 and U4.4 (Ctrl-C, Ctrl-D, the terminal afterwards)
//   Run 2: U4.3 (the restored calculations) and U4.5 (a line wider than the window)
//   Run 3: a paste of 70 lines, longer than calc reads at a time
//   Runs 4 and 5: SIGTERM and SIGHUP while a line is typed
//   Run 6: TERM=dumb, a terminal without escape sequences
//   Run 7: U4.6, input from a pipe
//   Run 8: output to a file
//   Run 9: Ans appears as soon as an operator is typed on an empty line (S7)
//   Run 10: U9.5, Ans appears as soon as -> is typed on an empty line
//   Run 11: Ans appears as soon as > is typed on an empty line (step 11)
//   Run 12: U13.3 and U13.4, symbols such as π
//   Run 13: :graph opens its page once (step 17), with a program of this test instead of `open`
//
// Usage: line_editing_test <calc program> <scratch folder (deleted and created again)>
// calc runs with HOME set to a folder inside the scratch folder, so the real session file
// is never touched. POSIX only.

#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "screen.hpp"
#include "test_files.hpp"

namespace fs = std::filesystem;
using calc::testing::Screen;

namespace {

constexpr int kColumns = 80;
constexpr int kRows = 24;

// The bytes that a terminal sends for these keys.
const std::string kUp = "\x1b[A";
const std::string kDown = "\x1b[B";
const std::string kLeft = "\x1b[D";
const std::string kRight = "\x1b[C";
const std::string kEnd = "\x1b[F";
const std::string kDelete = "\x1b[3~";
const std::string kBackspace = "\x7f";
const std::string kCtrlC = "\x03";
const std::string kCtrlD = "\x04";

int failures = 0;

void check(bool ok, std::string_view what) {
    std::cout << (ok ? "ok:     " : "FAILED: ") << what << '\n';
    if (!ok) ++failures;
}

[[noreturn]] void fail(std::string_view what) {
    std::cout << "FAILED: " << what << ": " << std::strerror(errno) << '\n';
    std::exit(1);
}

// Quotes a path for /bin/sh.
std::string quote(const fs::path& path) {
    std::string quoted = "'";
    for (const char c : path.string()) {
        if (c == '\'') {
            quoted += "'\\''";
        } else {
            quoted += c;
        }
    }
    return quoted + "'";
}

// Control characters shown as \x.., for messages.
std::string visible(std::string_view bytes) {
    std::string shown;
    for (const char c : bytes) {
        const auto b = static_cast<unsigned char>(c);
        shown += b < 0x20 || b == 0x7F ? std::format("\\x{:02x}", b) : std::string(1, c);
    }
    return shown;
}

std::string trim_end(std::string text) {
    text.erase(text.find_last_not_of(' ') + 1);
    return text;
}

// PENDIN and FLUSHO in c_lflag are not settings but the terminal's state (termios.h marks
// them so). macOS sets PENDIN itself when a program switches the terminal back to line-by-line
// input, so that what was typed in the meantime is shown again; it goes away with the next key.
constexpr tcflag_t kStateFlags = PENDIN | FLUSHO;

bool same_settings(const termios& a, const termios& b) {
    return a.c_iflag == b.c_iflag && a.c_oflag == b.c_oflag && a.c_cflag == b.c_cflag &&
           (a.c_lflag & ~kStateFlags) == (b.c_lflag & ~kStateFlags) &&
           std::memcmp(a.c_cc, b.c_cc, sizeof a.c_cc) == 0 && cfgetispeed(&a) == cfgetispeed(&b) &&
           cfgetospeed(&a) == cfgetospeed(&b);
}

// The settings in hexadecimal, for the message when a check fails.
std::string describe(const termios& t) {
    std::string text = std::format("iflag {:x}, oflag {:x}, cflag {:x}, lflag {:x}, cc", t.c_iflag,
                                   t.c_oflag, t.c_cflag, t.c_lflag);
    for (const cc_t c : t.c_cc) text += std::format(" {}", c);
    return text;
}

bool raw_mode(const termios& settings) { return (settings.c_lflag & (ICANON | ECHO)) == 0; }

bool exited_normally(const std::optional<int>& status) {
    return status && WIFEXITED(*status) && WEXITSTATUS(*status) == 0;
}

// A program running in a new pseudo-terminal of 80 x 24.
class Terminal {
  public:
    // Starts args[0] with the arguments args[1...]. Its environment has HOME=`home`,
    // TERM=`term`, and no XDG_DATA_HOME.
    Terminal(const std::vector<std::string>& args, const fs::path& home, std::string_view term) {
        master_ = posix_openpt(O_RDWR | O_NOCTTY);
        if (master_ < 0 || grantpt(master_) != 0 || unlockpt(master_) != 0) fail("posix_openpt");
        // The test keeps the program's side of the terminal open too, to read its settings.
        slave_ = open(ptsname(master_), O_RDWR | O_NOCTTY);
        if (slave_ < 0) fail("open the pseudo-terminal");
        winsize size{};
        size.ws_row = kRows;
        size.ws_col = kColumns;
        if (ioctl(slave_, TIOCSWINSZ, &size) != 0) fail("set the window size");
        if (tcgetattr(slave_, &before_) != 0) fail("tcgetattr");
        std::cout.flush();
        pid_ = fork();
        if (pid_ < 0) fail("fork");
        if (pid_ == 0) start_child(args, home, term);
    }

    ~Terminal() {
        if (pid_ > 0) {
            kill(pid_, SIGKILL);
            waitpid(pid_, nullptr, 0);
        }
        close(master_);
        close(slave_);
    }

    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

    // Types `keys`, as if pressed on the keyboard.
    void type(std::string_view keys) {
        if (write(master_, keys.data(), keys.size()) != static_cast<ssize_t>(keys.size())) {
            fail("write to the pseudo-terminal");
        }
    }

    // Reads what the program writes until `done` is true, for at most 10 seconds.
    bool wait_for(const std::function<bool()>& done) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!done()) {
            if (std::chrono::steady_clock::now() > deadline) return false;
            read_some(50);
        }
        return true;
    }

    // Waits at most 10 seconds for the program to end. Returns its status from waitpid.
    std::optional<int> wait_exit() {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < deadline) {
            int status = 0;
            if (waitpid(pid_, &status, WNOHANG) == pid_) {
                pid_ = -1;
                while (read_some(50)) {
                }  // what it wrote last
                return status;
            }
            read_some(20);
        }
        return std::nullopt;
    }

    // The terminal settings now, and before the program started.
    termios settings() const {
        termios settings{};
        tcgetattr(slave_, &settings);
        return settings;
    }
    const termios& before() const { return before_; }

    const Screen& screen() const { return screen_; }
    const std::string& output() const { return output_; }  // all bytes the program wrote
    pid_t pid() const { return pid_; }

  private:
    [[noreturn]] void start_child(const std::vector<std::string>& args, const fs::path& home,
                                  std::string_view term) {
        // The terminal becomes standard input, output and error. The program does not become
        // the terminal's controlling process (no setsid): on macOS the terminal is revoked
        // when that process ends, and the test could no longer check the settings afterwards.
        dup2(slave_, STDIN_FILENO);
        dup2(slave_, STDOUT_FILENO);
        dup2(slave_, STDERR_FILENO);
        close(master_);
        close(slave_);
        setenv("HOME", home.c_str(), 1);
        setenv("TERM", std::string(term).c_str(), 1);
        unsetenv("XDG_DATA_HOME");
        // The signals the test sends end the program, even if this test was started with
        // them ignored (by nohup, for example).
        for (const int signal_number : {SIGHUP, SIGINT, SIGTERM}) signal(signal_number, SIG_DFL);
        std::vector<char*> argv;
        for (const std::string& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
        argv.push_back(nullptr);
        execv(argv[0], argv.data());
        _exit(127);
    }

    // Reads what the program wrote, after waiting at most `milliseconds` for it. Returns
    // whether anything came.
    bool read_some(int milliseconds) {
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(master_, &ready);
        timeval timeout{milliseconds / 1000, (milliseconds % 1000) * 1000};
        if (select(master_ + 1, &ready, nullptr, nullptr, &timeout) <= 0) return false;
        std::array<char, 4096> buffer{};
        const ssize_t n = read(master_, buffer.data(), buffer.size());
        if (n <= 0) return false;
        const std::string_view bytes(buffer.data(), static_cast<std::size_t>(n));
        output_ += bytes;
        screen_.write(bytes);
        return true;
    }

    int master_ = -1;  // the test's side of the terminal
    int slave_ = -1;   // the program's side
    pid_t pid_ = -1;
    termios before_{};
    Screen screen_{kColumns, kRows};
    std::string output_;
};

// Waits for `done` and reports the check. If it fails, shows the screen.
bool expect(Terminal& terminal, const std::function<bool()>& done, std::string_view what) {
    const bool ok = terminal.wait_for(done);
    check(ok, what);
    if (!ok) std::cout << terminal.screen().dump();
    return ok;
}

// Checks that the terminal settings are as they were before the program started.
void check_settings_restored(const Terminal& terminal, std::string_view what) {
    const bool ok = same_settings(terminal.settings(), terminal.before());
    check(ok, what);
    if (!ok) {
        std::cout << "before: " << describe(terminal.before()) << '\n'
                  << "now:    " << describe(terminal.settings()) << '\n';
    }
}

// A condition: the cursor's row shows the prompt and `text` (ASCII, on one row), and the
// cursor is before the character at index `cursor`.
std::function<bool()> line_is(const Terminal& terminal, std::string text, std::size_t cursor) {
    return [&terminal, text = std::move(text), cursor] {
        const Screen& screen = terminal.screen();
        return screen.row(screen.cursor_row()) == trim_end("> " + text) &&
               screen.cursor_column() == static_cast<int>(2 + cursor);
    };
}

// A condition: the screen shows `text`, and then an empty prompt.
std::function<bool()> shows_then_prompt(const Terminal& terminal, std::string text) {
    return [&terminal, text = std::move(text), at_prompt = line_is(terminal, "", 0)] {
        return terminal.screen().contains(text) && at_prompt();
    };
}

void run_1(const fs::path& calc, const fs::path& home) {
    std::cout << "Run 1: U4.1, U4.2 and U4.4\n";
    Terminal t({calc.string()}, home, "xterm");
    expect(t, line_is(t, "", 0), "calc starts and shows the prompt");
    check(raw_mode(t.settings()), "while a line is typed, the terminal is in raw mode");

    t.type("1+2*3\r");
    expect(t, shows_then_prompt(t, "= 7"), "U4.1: 1+2*3 gives = 7");
    t.type(kUp);
    expect(t, line_is(t, "1+2*3", 5), "U4.1: Up brings back 1+2*3, the cursor at its end");
    t.type(kLeft + kLeft + kLeft + kLeft);
    expect(t, line_is(t, "1+2*3", 1), "U4.1: Left 4 times puts the cursor on the +");
    t.type(kDelete + "-");
    expect(t, line_is(t, "1-2*3", 2), "U4.1: Delete and - make it 1-2*3");
    t.type("\r");
    expect(t, shows_then_prompt(t, "= -5"), "U4.1: 1-2*3 gives = -5");

    // Since step 13, a missing ) at the end is added (S4), so 2*(3+4 is no error any more:
    // 2*(3+ is, as 2*(3+) is incomplete.
    t.type("2*(3+\r");
    expect(t, shows_then_prompt(t, "Error: Missing a number before ')'"),
           "U4.2: 2*(3+ reports what is missing");
    t.type(kUp);
    expect(t, line_is(t, "2*(3+", 5), "U4.2: Up brings back 2*(3+");
    t.type(kLeft + kLeft + kLeft);
    expect(t, line_is(t, "2*(3+", 2), "U4.2: Left 3 times");
    t.type(kEnd);
    expect(t, line_is(t, "2*(3+", 5), "U4.2: End goes to the end of the line");
    t.type("4)\r");
    expect(t, shows_then_prompt(t, "= 14"), "U4.2: 2*(3+4) gives = 14");

    t.type("12345");
    expect(t, line_is(t, "12345", 5), "U4.4: 12345 is typed");
    t.type(kCtrlC);
    expect(t, shows_then_prompt(t, "> 12345^C"), "U4.4: Ctrl-C drops the line; a new prompt");
    t.type("6*7\r");
    expect(t, shows_then_prompt(t, "= 42"), "U4.4: calc goes on: 6*7 gives = 42");
    check(t.output().find("= 12345") == std::string::npos,
          "U4.4: the dropped line was not calculated");
    t.type(kUp + kUp + kUp);
    expect(
        t, line_is(t, "2*(3+", 5),
        "Up goes back through 6*7 and 2*(3+4) to 2*(3+: errors are kept, the dropped line is not");
    t.type(kCtrlC);
    expect(t, line_is(t, "", 0), "Ctrl-C drops the recalled line");
    t.type(kCtrlD);
    check(exited_normally(t.wait_exit()), "U4.4: Ctrl-D on an empty line ends calc normally");
    check_settings_restored(t, "U4.4: afterwards the terminal settings are as before calc started");
    t.type("abc");
    expect(
        t, [&t] { return t.output().ends_with("abc"); },
        "U4.4: the terminal shows what is typed again");
}

void run_2(const fs::path& calc, const fs::path& home) {
    std::cout << "Run 2: U4.3 and U4.5, with the session file from run 1\n";
    Terminal t({calc.string()}, home, "xterm");
    expect(t, shows_then_prompt(t, "Restored 4 calculations"),
           "U4.3: calc restores 4 calculations");
    for (const std::string line : {"6*7", "2*(3+4)", "1-2*3", "1+2*3"}) {
        t.type(kUp);
        expect(t, line_is(t, line, line.size()), std::format("U4.3: Up shows {}", line));
    }
    t.type(kUp + kDown);
    expect(t, line_is(t, "1-2*3", 5), "U4.3: Up at the oldest line stays there, then Down");
    t.type(kDown + kDown + kDown);
    expect(t, line_is(t, "", 0), "U4.3: Down goes back to the empty line");

    // U4.5: 60 times 1+ and a last 1, 121 characters: wider than the window.
    const Screen& screen = t.screen();
    const int top = screen.cursor_row();  // the prompt's row
    const auto cursor_at = [&screen, top](std::size_t cursor) {
        return [&screen, top, cursor] {
            const int position = 2 + static_cast<int>(cursor);
            return screen.cursor_row() == top + position / kColumns &&
                   screen.cursor_column() == position % kColumns;
        };
    };
    std::string text;
    bool ok = true;
    for (int i = 0; i < 121 && ok; ++i) {
        text += i % 2 == 0 ? '1' : '+';
        t.type(text.substr(text.size() - 1));
        ok = t.wait_for(cursor_at(text.size()));
    }
    check(ok, "U4.5: typing 1+1+...+1, the cursor is in its place after each key");
    const auto rows_show = [&screen, top](const std::string& line) {
        const std::string shown = "> " + line;
        return screen.row(top) == shown.substr(0, kColumns) &&
               screen.row(top + 1) == shown.substr(kColumns) && screen.row(top + 2).empty();
    };
    check(rows_show(text), "U4.5: the line goes on over 2 rows");
    for (std::size_t cursor = text.size(); cursor > 61 && ok;) {
        t.type(kLeft);
        ok = t.wait_for(cursor_at(--cursor));
    }
    check(ok, "U4.5: Left 60 times, the cursor is in its place after each key");
    t.type(kBackspace);
    ok = t.wait_for(cursor_at(60));
    t.type(kBackspace);
    text.erase(59, 2);
    ok = ok && t.wait_for([&] { return cursor_at(59)() && rows_show(text); });
    check(ok, "U4.5: 2 Backspaces delete +1 from the middle; the rows show the rest");
    if (!ok) std::cout << screen.dump();
    t.type("\r");
    expect(t, shows_then_prompt(t, "= 60"), "U4.5: the line gives = 60");
    t.type(":quit\r");
    check(exited_normally(t.wait_exit()), ":quit ends calc normally");
    check_settings_restored(t, "afterwards the terminal settings are as before");
}

// A paste of 70 lines (341 bytes). calc reads at most 256 bytes at a time, so the rest waits
// in the terminal while calc calculates the first lines with the terminal in its normal mode.
// Switching back to raw mode must keep it (TCSADRAIN); TCSAFLUSH would throw it away.
void run_paste(const fs::path& calc, const fs::path& home) {
    std::cout << "Run 3: a paste of 70 lines\n";
    Terminal t({calc.string()}, home, "xterm");
    expect(t, line_is(t, "", 0), "calc starts and shows the prompt");
    std::string paste;
    for (int i = 1; i <= 70; ++i) paste += std::format("{}+1\r", i);
    t.type(paste);
    expect(
        t, [&t] { return t.output().find("= 71\r\n") != std::string::npos; },
        "the last line of the paste is calculated");
    bool all = true;
    for (int i = 1; i <= 70; ++i) {
        all = all && t.output().find(std::format("= {}\r\n", i + 1)) != std::string::npos;
    }
    check(all, "every line of the paste is calculated");
    // After "= 71", calc still has to switch back to raw mode. Until then, Linux takes Ctrl-D as
    // the end of a file, and calc never sees the key.
    expect(
        t, [&t, at_prompt = line_is(t, "", 0)] { return at_prompt() && raw_mode(t.settings()); },
        "calc waits for the next line");
    t.type(kCtrlD);
    check(exited_normally(t.wait_exit()), "Ctrl-D ends calc normally");
}

// SIGTERM or SIGHUP (the terminal window was closed) while a line is typed.
void run_signal(const fs::path& calc, const fs::path& home, int number, int signal_number,
                std::string_view name) {
    std::cout << std::format("Run {}: {} while a line is typed\n", number, name);
    Terminal t({calc.string()}, home, "xterm");
    expect(t, line_is(t, "", 0), "calc starts and shows the prompt");
    t.type("1+");
    expect(t, line_is(t, "1+", 2), "1+ is typed");
    check(raw_mode(t.settings()), "the terminal is in raw mode");
    kill(t.pid(), signal_number);
    const std::optional<int> status = t.wait_exit();
    check(status && WIFSIGNALED(*status) && WTERMSIG(*status) == signal_number,
          std::format("{} ends calc", name));
    check_settings_restored(t, std::format("after {}, the terminal settings are as before", name));
}

void run_dumb_terminal(const fs::path& calc, const fs::path& home) {
    std::cout << "Run 6: TERM=dumb, a terminal that does not understand escape sequences\n";
    Terminal t({calc.string()}, home, "dumb");
    expect(t, [&t] { return t.output().ends_with("> "); }, "calc shows a plain prompt");
    t.type("1+1\r");
    expect(t, [&t] { return t.screen().contains("= 2"); }, "1+1 gives = 2");
    check_settings_restored(t, "calc does not change the terminal settings");
    t.type(kCtrlD);
    check(exited_normally(t.wait_exit()), "Ctrl-D ends calc normally");
    check(t.output().find('\x1b') == std::string::npos, "calc wrote no escape sequences");
}

void run_ans(const fs::path& calc, const fs::path& home) {
    std::cout << "Run 9: an operator typed on an empty line comes after Ans (S7)\n";
    Terminal t({calc.string()}, home, "xterm");
    expect(t, line_is(t, "", 0), "calc starts and shows the prompt");
    t.type("3*4\r");
    expect(t, shows_then_prompt(t, "= 12"), "3*4 gives = 12");
    t.type("*");
    expect(t, line_is(t, "Ans*", 4), "* on the empty line shows Ans* at once");
    t.type("2\r");
    expect(t, shows_then_prompt(t, "= 24"), "Ans*2 gives = 24");
    t.type("-");
    expect(t, line_is(t, "-", 1), "- on the empty line stays -: it starts a negative number");
    t.type("2\r");
    expect(t, shows_then_prompt(t, "= -2"), "-2 gives = -2");
    t.type(kUp + kUp);
    expect(t, line_is(t, "Ans*2", 5), "Up twice brings back Ans*2, as it was shown");
    t.type(kCtrlC);
    expect(t, line_is(t, "", 0), "Ctrl-C drops the recalled line");
    t.type(":quit\r");
    check(exited_normally(t.wait_exit()), ":quit ends calc normally");
    check_settings_restored(t, "afterwards the terminal settings are as before");
}

void run_store_ans(const fs::path& calc, const fs::path& home) {
    std::cout << "Run 10: U9.5, -> typed on an empty line comes after Ans\n";
    Terminal t({calc.string()}, home, "xterm");
    expect(t, line_is(t, "", 0), "calc starts and shows the prompt");
    t.type("3*4\r");
    expect(t, shows_then_prompt(t, "= 12"), "3*4 gives = 12");
    t.type("-");
    expect(t, line_is(t, "-", 1), "- on the empty line stays -: it may start a negative number");
    t.type(">");
    expect(t, line_is(t, "Ans->", 5), "> right after it shows Ans-> at once");
    t.type("A\r");
    expect(t, shows_then_prompt(t, "= 12"), "Ans->A stores 12 and shows = 12");
    t.type("A+1\r");
    expect(t, shows_then_prompt(t, "= 13"), "A is 12 now: A+1 gives = 13");
    t.type(kUp + kUp);
    expect(t, line_is(t, "Ans->A", 6), "Up twice brings back Ans->A, as it was shown");
    t.type(kCtrlC);
    expect(t, line_is(t, "", 0), "Ctrl-C drops the recalled line");
    t.type(":quit\r");
    check(exited_normally(t.wait_exit()), ":quit ends calc normally");
    check_settings_restored(t, "afterwards the terminal settings are as before");
}

void run_fraction_ans(const fs::path& calc, const fs::path& home) {
    std::cout << "Run 11: > typed on an empty line comes after Ans (step 11)\n";
    Terminal t({calc.string()}, home, "xterm");
    expect(t, line_is(t, "", 0), "calc starts and shows the prompt");
    t.type("0.75\r");
    expect(t, shows_then_prompt(t, "= 0.75"), "0.75 gives = 0.75");
    t.type(">");
    expect(t, line_is(t, "Ans>", 4), "> on the empty line shows Ans> at once");
    t.type("Frac\r");
    expect(t, shows_then_prompt(t, "= 3/4"), "Ans>Frac gives = 3/4");
    t.type("Ans*8\r");
    expect(t, shows_then_prompt(t, "= 6"), "Ans is still the number 0.75: Ans*8 gives = 6");
    t.type(kUp + kUp);
    expect(t, line_is(t, "Ans>Frac", 8), "Up twice brings back Ans>Frac, as it was shown");
    t.type(kCtrlC);
    expect(t, line_is(t, "", 0), "Ctrl-C drops the recalled line");
    t.type(":quit\r");
    check(exited_normally(t.wait_exit()), ":quit ends calc normally");
    check_settings_restored(t, "afterwards the terminal settings are as before");
}

// U13.3 and U13.4 (step 13): the bytes that a Mac sends for Option-P, Option-V and Option-/,
// which type π, √ and ÷; a symbol is moved over and deleted whole.
void run_symbols(const fs::path& calc, const fs::path& home) {
    std::cout << "Run 12: U13.3 and U13.4, symbols such as π\n";
    Terminal t({calc.string()}, home, "xterm");
    expect(t, line_is(t, "", 0), "calc starts and shows the prompt");
    t.type("2π\r");
    expect(t, shows_then_prompt(t, "= 6.283185307"), "U13.3: 2π gives = 6.283185307");
    t.type("√(16)\r");
    expect(t, shows_then_prompt(t, "= 4"), "U13.3: √(16) gives = 4");
    t.type("9÷3\r");
    expect(t, shows_then_prompt(t, "= 3"), "U13.3: 9÷3 gives = 3");
    t.type("2π+5");  // π takes 1 column, so the cursor is in column 4 of the line
    expect(t, line_is(t, "2π+5", 4), "U13.4: 2π+5 is typed");
    t.type(kLeft + kLeft);
    expect(t, line_is(t, "2π+5", 2), "U13.4: Left twice puts the cursor on the +");
    t.type(kLeft);
    expect(t, line_is(t, "2π+5", 1), "U13.4: Left once more moves over the whole π");
    t.type(kRight + kBackspace);
    expect(t, line_is(t, "2+5", 1), "U13.4: Right, then Backspace deletes the whole π");
    t.type("\r");
    expect(t, shows_then_prompt(t, "= 7"), "U13.4: 2+5 gives = 7");
    t.type("×");
    expect(t, line_is(t, "Ans×", 4), "× on the empty line shows Ans× at once (S7)");
    t.type("2\r");
    expect(t, shows_then_prompt(t, "= 14"), "Ans×2 gives = 14");
    t.type(":quit\r");
    check(exited_normally(t.wait_exit()), ":quit ends calc normally");
    check_settings_restored(t, "afterwards the terminal settings are as before");
}

// :graph and :open show the page with the system's program for it: `open` on macOS, `xdg-open` on
// Linux. Here PATH starts with a folder that has others with these names, so no browser opens.
// They write down what they were asked to open. Files in `home` tell them to fail or to be slow.
void run_graph(const fs::path& calc, const fs::path& home, const fs::path& programs) {
    std::cout << "Run 13: :graph opens its page once (step 17)\n";
    fs::create_directories(programs);
    for (const char* name : {"open", "xdg-open"}) {
        calc::testing::write_file(programs / name,
                                  "#!/bin/sh\n"
                                  "echo \"$1\" >> \"$HOME/opened.txt\"\n"
                                  "echo noise; echo noise >&2\n"
                                  "if [ -e \"$HOME/slow\" ]; then sleep 15; fi\n"
                                  "if [ -e \"$HOME/broken\" ]; then exit 1; fi\n");
        fs::permissions(programs / name, fs::perms::owner_all);
    }
    const char* path = std::getenv("PATH");
    const std::string old_path = path == nullptr ? "/usr/bin:/bin" : path;
    setenv("PATH", std::format("{}:{}", programs.string(), old_path).c_str(), 1);
    Terminal t({calc.string()}, home, "xterm");
    setenv("PATH", old_path.c_str(), 1);

    const std::string page = (home / ".local/share/calc/graph.html").string() + "\n";
    const auto opened = [&] {
        return fs::exists(home / "opened.txt") ? calc::testing::read_file(home / "opened.txt") : "";
    };
    const std::string first =
        "Opened ~/.local/share/calc/graph.html: it will show each new graph "
        "by itself.";
    expect(t, line_is(t, "", 0), "calc starts and shows the prompt");
    t.type("Y1=x^2\r");
    expect(t, shows_then_prompt(t, "Y1 = x^2"), "Y1 is defined");
    calc::testing::write_file(home / "broken", "");
    t.type(":graph\r");
    expect(
        t, [&] { return t.output().contains("Warning: the page was not opened: '"); },
        "if the page cannot be opened, :graph says so");
    fs::remove(home / "broken");
    t.type(":graph\r");
    expect(t, shows_then_prompt(t, first), "the next :graph opens it");
    check(opened() == page + page, "it was opened twice so far: the failure, then the success");
    t.type(":graph\r");
    expect(t, shows_then_prompt(t, "The open page shows it (:open opens the page again)."),
           "one more :graph does not open another one");
    check(opened() == page + page, "nothing was opened this time");
    calc::testing::write_file(home / "slow", "");
    t.type(":open\r");
    // Not shows_then_prompt: the line of the first :graph is on the screen, too, and starts the
    // same. In the output, only this one ends after ".html".
    const std::function<bool()> at_prompt = line_is(t, "", 0);
    expect(
        t, [&] { return t.output().contains("calc/graph.html\r\n") && at_prompt(); },
        ":open opens it again, and does not wait for a program that goes on running");
    check(opened() == page + page + page, "it was opened a third time");
    check(!t.output().contains("noise"), "what that program prints is not on the screen");
    t.type(":quit\r");
    check(exited_normally(t.wait_exit()), ":quit ends calc normally");
    check_settings_restored(t, "afterwards the terminal settings are as before");
}

void run_pipe(const fs::path& calc, const fs::path& home) {
    std::cout << "Run 7: U4.6, input from a pipe and output to the terminal\n";
    Terminal t({"/bin/sh", "-c", std::format("printf '1+1\\n' | {}", quote(calc))}, home, "xterm");
    check(exited_normally(t.wait_exit()), "calc ends at the end of the input");
    const std::string expected =
        "Calculator. Type an expression such as (1+2)*3, or :help.\r\n"
        "Calculations will be saved in '~/.local/share/calc/session.txt'.\r\n"
        "= 2\r\n";
    check(t.output() == expected, "U4.6: the output is as before: no prompt, no escape sequences");
    if (t.output() != expected) std::cout << "calc wrote: " << visible(t.output()) << '\n';
}

void run_output_to_file(const fs::path& calc, const fs::path& home, const fs::path& file) {
    std::cout << "Run 8: input from the terminal, output to a file\n";
    Terminal t({"/bin/sh", "-c", std::format("{} > {}", quote(calc), quote(file))}, home, "xterm");
    t.type("2+2\r");
    expect(
        t, [&t] { return t.screen().contains("2+2"); },
        "the terminal itself shows what is typed (no line editing)");
    check_settings_restored(t, "calc does not change the terminal settings");
    t.type(kCtrlD);
    check(exited_normally(t.wait_exit()), "Ctrl-D ends calc normally");
    const std::string written = calc::testing::read_file(file);
    check(written.find("= 4\n") != std::string::npos && written.find('\x1b') == std::string::npos,
          "the file has = 4 and no escape sequences");
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc != 3) {
        std::cerr << "Usage: line_editing_test <calc program> <scratch folder>\n";
        return 2;
    }
    const fs::path calc = fs::absolute(argv[1]);
    const fs::path scratch = fs::absolute(argv[2]);
    fs::remove_all(scratch);
    for (const char* folder :
         {"home", "home-paste", "home-dumb", "home-pipe", "home-file", "home-ans", "home-store",
          "home-fraction", "home-symbols", "home-graph"}) {
        fs::create_directories(scratch / folder);
    }

    run_1(calc, scratch / "home");
    run_2(calc, scratch / "home");
    run_paste(calc, scratch / "home-paste");
    run_signal(calc, scratch / "home", 4, SIGTERM, "SIGTERM");
    run_signal(calc, scratch / "home", 5, SIGHUP, "SIGHUP");
    run_dumb_terminal(calc, scratch / "home-dumb");
    run_pipe(calc, scratch / "home-pipe");
    run_output_to_file(calc, scratch / "home-file", scratch / "out.txt");
    run_ans(calc, scratch / "home-ans");
    run_store_ans(calc, scratch / "home-store");
    run_fraction_ans(calc, scratch / "home-fraction");
    run_symbols(calc, scratch / "home-symbols");
    run_graph(calc, scratch / "home-graph", scratch / "programs");

    if (failures == 0) {
        std::cout << "All checks passed.\n";
        return 0;
    }
    std::cout << failures << " checks failed.\n";
    return 1;
}

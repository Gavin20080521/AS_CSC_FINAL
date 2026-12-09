#include "terminal.hpp"

#if defined(_WIN32)
#error "Line editing uses POSIX terminal functions; Windows is not supported yet."
#endif

#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <csignal>
#include <cstddef>
#include <utility>

namespace calc::cli {
namespace {

// The terminal's settings from before raw mode, and whether raw mode is on now. The signal
// handler below needs them, so they are global. A signal handler may only use a global
// variable of type volatile sig_atomic_t safely, hence raw_mode_on.
termios saved_settings{};
volatile std::sig_atomic_t raw_mode_on = 0;

// The signals that end the program and can be caught. (SIGKILL, from kill -9, cannot be
// caught: after it the terminal may stay in raw mode; typing `reset` and Enter fixes that.)
constexpr std::array kSignals = {SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGABRT,
                                 SIGFPE, SIGBUS, SIGSEGV, SIGTERM};
std::array<struct sigaction, kSignals.size()> previous_actions{};

// Runs when one of kSignals arrives: puts the terminal's settings back, then lets the signal do
// what it would have done without this handler, which ends the program. A signal handler may
// only call async-signal-safe functions; tcsetattr, sigaction and raise are.
void on_signal(int signal_number) {
    if (raw_mode_on != 0) tcsetattr(STDIN_FILENO, TCSANOW, &saved_settings);
    for (std::size_t i = 0; i < kSignals.size(); ++i) {
        if (kSignals[i] == signal_number) sigaction(signal_number, &previous_actions[i], nullptr);
    }
    std::raise(signal_number);  // delivered as soon as this handler returns
}

void install_signal_handlers() {
    static bool installed = false;
    if (installed) return;
    installed = true;
    for (std::size_t i = 0; i < kSignals.size(); ++i) {
        sigaction(kSignals[i], nullptr, &previous_actions[i]);
        // A signal that was ignored when calc started (nohup ignores SIGHUP) stays ignored.
        if (previous_actions[i].sa_handler == SIG_IGN) continue;
        struct sigaction action{};
        action.sa_handler = on_signal;
        sigemptyset(&action.sa_mask);
        sigaction(kSignals[i], &action, nullptr);
    }
}

// While an object of this class exists, the terminal is in raw mode: each key reaches calc at
// once, the terminal does not show it, and Ctrl-C is a key rather than a signal. The
// destructor puts the old settings back, however the function that made the object ends.
class RawMode {
  public:
    RawMode() {
        install_signal_handlers();
        if (tcgetattr(STDIN_FILENO, &saved_settings) != 0) return;
        termios raw = saved_settings;
        // Input bytes as they are: Enter stays \r, Ctrl-S and Ctrl-Q do not pause the output,
        // and all 8 bits of each byte are kept (UTF-8 needs them).
        raw.c_iflag &= ~static_cast<tcflag_t>(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
        raw.c_cflag |= CS8;
        // Each key at once, not shown by the terminal; Ctrl-C, Ctrl-Z, Ctrl-\ and Ctrl-V are
        // plain keys. The output settings stay as they were, so \n still starts a new row.
        raw.c_lflag &= ~static_cast<tcflag_t>(ECHO | ICANON | IEXTEN | ISIG);
        raw.c_cc[VMIN] = 1;  // read() waits for at least one byte
        raw.c_cc[VTIME] = 0;
        raw_mode_on = 1;
        // TCSADRAIN, not TCSAFLUSH: TCSAFLUSH would throw away the keys typed while calc was
        // busy, such as the rest of a paste (docs/experiments/terminal_typeahead.cpp).
        active_ = tcsetattr(STDIN_FILENO, TCSADRAIN, &raw) == 0;
        if (!active_) raw_mode_on = 0;
    }

    ~RawMode() {
        if (!active_) return;
        tcsetattr(STDIN_FILENO, TCSADRAIN, &saved_settings);
        raw_mode_on = 0;
    }

    RawMode(const RawMode&) = delete;
    RawMode& operator=(const RawMode&) = delete;

  private:
    bool active_ = false;
};

// Waits for bytes from the terminal and reads them. With `briefly`, waits at most 100 ms and
// returns "" if nothing came. Returns nothing at the end of the input or after an error.
// (select, not poll: "poll() does not support devices" on macOS, says its manual page.)
std::optional<std::string> read_input(bool briefly) {
    while (true) {
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(STDIN_FILENO, &ready);
        timeval timeout{0, 100'000};  // 100 ms
        const int count =
            select(STDIN_FILENO + 1, &ready, nullptr, nullptr, briefly ? &timeout : nullptr);
        if (count < 0 && errno == EINTR) continue;  // a signal, such as SIGWINCH (window resized)
        if (count < 0) return std::nullopt;
        if (count == 0) return std::string();
        std::array<char, 256> buffer{};
        const ssize_t n = read(STDIN_FILENO, buffer.data(), buffer.size());
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return std::nullopt;
        return std::string(buffer.data(), static_cast<std::size_t>(n));
    }
}

// How many columns the window has now; 80 if the terminal does not say.
int window_columns() {
    winsize size{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col > 0) return size.ws_col;
    return 80;
}

}  // namespace

TerminalLines::TerminalLines(std::ostream& out, std::vector<std::string> history)
    : out_(out), reader_("> ", std::move(history)) {}

std::optional<InputLine> TerminalLines::next_line() {
    out_.flush();  // what calc printed so far goes out before the terminal changes mode
    const RawMode raw_mode;
    write(reader_.start(window_columns()));
    std::string bytes;  // nothing new at first: the bytes left over from the last line
    while (true) {
        const LineReader::Result result = reader_.feed(bytes, window_columns());
        write(result.output);
        if (result.status == LineReader::Status::Done) return result.line;
        if (result.status == LineReader::Status::EndOfInput) return std::nullopt;
        std::optional<std::string> input = read_input(reader_.waiting());
        if (!input) return std::nullopt;        // the terminal was closed
        if (input->empty()) reader_.give_up();  // ESC and then nothing for 100 ms: the Esc key
        bytes = std::move(*input);
    }
}

void TerminalLines::write(std::string_view bytes) { out_ << bytes << std::flush; }

}  // namespace calc::cli

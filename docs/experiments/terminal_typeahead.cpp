// Are keys that were typed while a program calculated kept when it switches the terminal
// between raw mode and its normal mode? Compares the two ways of switching: TCSADRAIN and
// TCSAFLUSH. Results are recorded in docs/04-first-loop.md, section 3.8 (Apple clang 21.0.0,
// macOS 27.0 arm64, 2026-12-08):
//
//   TCSADRAIN: "y\n"    the second line, typed together with the first, is kept
//   TCSAFLUSH: ""       it is thrown away
//
// This is why calc's line editor switches with TCSADRAIN (apps/cli/terminal.cpp): with
// TCSAFLUSH, the rest of a paste of several lines would be lost.
//
// Build and run from the repository root (POSIX only):
//   mkdir -p build
//   clang++ -std=c++23 docs/experiments/terminal_typeahead.cpp -o build/terminal_typeahead
//   ./build/terminal_typeahead
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace {

// Whether `fd` has something to read within `milliseconds`.
bool readable(int fd, int milliseconds) {
    fd_set ready;
    FD_ZERO(&ready);
    FD_SET(fd, &ready);
    timeval timeout{milliseconds / 1000, (milliseconds % 1000) * 1000};
    return select(fd + 1, &ready, nullptr, nullptr, &timeout) == 1;
}

void say(const std::string& text) { (void)!write(STDOUT_FILENO, text.data(), text.size()); }

// In the pseudo-terminal: raw mode, read the first line ("x\n"), then normal mode and raw mode
// again, both switched with `how`, as calc does between two lines. Then report what is left.
int child(int how) {
    termios normal{};
    tcgetattr(STDIN_FILENO, &normal);
    termios raw = normal;
    raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSADRAIN, &raw);
    say("READY\n");
    char c = 0;
    for (int got = 0; got < 2;) {  // exactly "x\n", one byte at a time
        if (read(STDIN_FILENO, &c, 1) != 1) return 1;
        ++got;
    }
    tcsetattr(STDIN_FILENO, how, &normal);  // "calculating"
    usleep(300'000);
    tcsetattr(STDIN_FILENO, how, &raw);  // the next line
    std::string rest;
    while (readable(STDIN_FILENO, 300)) {
        char buffer[64];
        const ssize_t n = read(STDIN_FILENO, buffer, sizeof buffer);
        if (n <= 0) break;
        rest.append(buffer, static_cast<std::size_t>(n));
    }
    std::string shown;
    for (const char ch : rest) shown += ch == '\n' ? std::string("\\n") : std::string(1, ch);
    say("GOT \"" + shown + "\"\n");
    tcsetattr(STDIN_FILENO, TCSADRAIN, &normal);
    return 0;
}

void run(int how, const char* name) {
    const int master = posix_openpt(O_RDWR | O_NOCTTY);
    grantpt(master);
    unlockpt(master);
    const char* slave_name = ptsname(master);
    const pid_t pid = fork();
    if (pid == 0) {
        setsid();
        const int slave = open(slave_name, O_RDWR);
        ioctl(slave, TIOCSCTTY, 0);
        dup2(slave, STDIN_FILENO);
        dup2(slave, STDOUT_FILENO);
        dup2(slave, STDERR_FILENO);
        close(slave);
        close(master);
        _exit(child(how));
    }
    std::string out;
    bool typed = false;
    while (readable(master, 2000)) {
        char buffer[256];
        const ssize_t n = read(master, buffer, sizeof buffer);
        if (n <= 0) break;
        out.append(buffer, static_cast<std::size_t>(n));
        if (!typed && out.find("READY") != std::string::npos) {
            (void)!write(master, "x\ny\n", 4);  // two lines at once, like a paste
            typed = true;
        }
        if (out.find("GOT ") != std::string::npos && out.ends_with("\n")) break;
    }
    waitpid(pid, nullptr, 0);
    close(master);
    const std::size_t got = out.find("GOT ");
    std::printf("%s: %s", name, got == std::string::npos ? "no answer\n" : out.c_str() + got + 4);
}

}  // namespace

int main() {
    run(TCSADRAIN, "TCSADRAIN");
    run(TCSAFLUSH, "TCSAFLUSH");
}

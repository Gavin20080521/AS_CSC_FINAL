// After a program in a pseudo-terminal ends, can another process that has the same terminal
// open still use it? It depends on whether the program was the terminal's controlling
// process (setsid and TIOCSCTTY, as a shell in a terminal window is). Results are recorded in
// docs/04-first-loop.md, section 5 (Apple clang 21.0.0, macOS 27.0 arm64, 2026-12-08):
//
//   controlling process: tcgetattr fails (errno 25); echo ""
//   plain child:         tcgetattr works (errno 0); echo "abc"
//
// errno 25 is ENOTTY ("Inappropriate ioctl for device"), and nothing typed is echoed back.
//
// So on macOS the terminal is revoked when its controlling process ends. This is why
// tests/line_editing_test.cpp does not make calc the controlling process: the test checks the
// terminal's settings after calc has ended.
//
// Build and run from the repository root (POSIX only):
//   mkdir -p build
//   clang++ -std=c++23 docs/experiments/pty_session_leader.cpp -o build/pty_session_leader
//   ./build/pty_session_leader
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <string>

namespace {

// What arrives on `fd` within `milliseconds` of quiet.
std::string read_all(int fd, int milliseconds) {
    std::string text;
    while (true) {
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(fd, &ready);
        timeval timeout{milliseconds / 1000, (milliseconds % 1000) * 1000};
        if (select(fd + 1, &ready, nullptr, nullptr, &timeout) != 1) break;
        char buffer[256];
        const ssize_t n = read(fd, buffer, sizeof buffer);
        if (n <= 0) break;
        text.append(buffer, static_cast<std::size_t>(n));
    }
    return text;
}

void run(bool controlling_process) {
    const int master = posix_openpt(O_RDWR | O_NOCTTY);
    grantpt(master);
    unlockpt(master);
    const char* name = ptsname(master);
    const int slave = open(name, O_RDWR | O_NOCTTY);  // kept open by this process
    const pid_t pid = fork();
    if (pid == 0) {
        if (controlling_process) {
            setsid();
            const int tty = open(name, O_RDWR);
            ioctl(tty, TIOCSCTTY, 0);
            dup2(tty, STDIN_FILENO);
            dup2(tty, STDOUT_FILENO);
            dup2(tty, STDERR_FILENO);
        } else {
            dup2(slave, STDIN_FILENO);
            dup2(slave, STDOUT_FILENO);
            dup2(slave, STDERR_FILENO);
        }
        execl("/bin/echo", "echo", "hi", static_cast<char*>(nullptr));
        _exit(127);
    }
    int status = 0;
    while (waitpid(pid, &status, WNOHANG) == 0) read_all(master, 20);  // the child's "hi"
    read_all(master, 100);
    termios settings{};
    const int result = tcgetattr(slave, &settings);
    const int error = errno;
    (void)!write(master, "abc", 3);
    const std::string echo = read_all(master, 300);
    std::printf("%s tcgetattr %s (errno %d); echo \"%s\"\n",
                controlling_process ? "controlling process:" : "plain child:        ",
                result == 0 ? "works" : "fails", result == 0 ? 0 : error, echo.c_str());
    close(slave);
    close(master);
}

}  // namespace

int main() {
    run(true);
    run(false);
}

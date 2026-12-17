#include "open_file.hpp"

#if defined(_WIN32)
#error "Opening a file uses POSIX functions; Windows is not supported yet."
#endif

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <format>
#include <system_error>
#include <thread>

extern char** environ;

namespace calc::cli {

std::expected<void, std::string> open_with_system(const std::filesystem::path& path) {
#if defined(__APPLE__)
    std::string program = "open";
#else
    std::string program = "xdg-open";
#endif
    std::string file = path.string();
    // Not system("open " + file): a shell would read spaces and quotes in the name.
    const std::array<char*, 3> arguments = {program.data(), file.data(), nullptr};

    // What the program prints would end up between calc's own lines.
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    pid_t child = 0;
    const int problem =
        posix_spawnp(&child, program.c_str(), &actions, nullptr, arguments.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (problem != 0) {
        return std::unexpected(std::format("cannot start '{}': {}", program,
                                           std::generic_category().message(problem)));
    }
    // That is usually done at once. But on some Linux systems xdg-open runs the browser itself and
    // ends with it, so after 3 seconds calc goes on without waiting.
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (std::chrono::steady_clock::now() < deadline) {
        int status = 0;
        if (waitpid(child, &status, WNOHANG) == child) {
            if (WIFEXITED(status) && WEXITSTATUS(status) == 0) return {};
            return std::unexpected(std::format("'{}' did not work", program));
        }
        std::this_thread::sleep_for(10ms);
    }
    return {};
}

}  // namespace calc::cli

// Runs two calc programs on one session file at the same time, as in two terminal windows:
//
//   1. A starts, calculates 1+1, and stays open.
//   2. B starts on the same file, calculates 2+2, and quits.
//   3. A calculates 3+3 and quits.
//   4. The file is checked.
//   5. B starts again, now alone, and calculates 4+4.
//
// A calculation must never disappear from the file without a warning. Only one program at
// a time may write the file: B is told at the start that it cannot save, cannot use
// :recover or :reset, and can save again once A has quit.
//
// Usage: two_programs_test <calc program> <scratch folder (deleted and created again)>
// POSIX only: it uses popen() to keep A running while B runs.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <thread>

namespace fs = std::filesystem;

namespace {

int failures = 0;

void check(bool ok, std::string_view what) {
    std::cout << (ok ? "ok:     " : "FAILED: ") << what << '\n';
    if (!ok) ++failures;
}

bool contains(std::string_view text, std::string_view part) {
    return text.find(part) != std::string_view::npos;
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void write_file(const fs::path& path, std::string_view text) {
    std::ofstream out(path, std::ios::binary);
    out << text;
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

// Runs calc with `input` until it ends, and returns what it printed.
std::string run_to_end(const fs::path& calc, const fs::path& file, const fs::path& folder,
                       std::string_view name, std::string_view input) {
    const fs::path in = folder / std::format("{}.in", name);
    const fs::path out = folder / std::format("{}.out", name);
    write_file(in, input);
    const std::string command = std::format("{} --session {} < {} > {} 2>&1", quote(calc),
                                            quote(file), quote(in), quote(out));
    check(std::system(command.c_str()) == 0, std::format("{} ends normally", name));
    return read_file(out);
}

// Waits up to 10 seconds for the file to contain exactly `expected`.
bool wait_for(const fs::path& file, std::string_view expected) {
    for (int i = 0; i < 1000; ++i) {
        if (read_file(file) == expected) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc != 3) {
        std::cerr << "Usage: two_programs_test <calc program> <scratch folder>\n";
        return 2;
    }
    const fs::path calc = argv[1];
    const fs::path folder = argv[2];
    fs::remove_all(folder);
    fs::create_directories(folder);
    const fs::path file = folder / "session.txt";

    // 1. A reads from a pipe, so it stays open until the pipe is closed.
    const std::string command_a =
        std::format("{} --session {} > {} 2>&1", quote(calc), quote(file), quote(folder / "a.out"));
    FILE* a = popen(command_a.c_str(), "w");
    if (a == nullptr) {
        std::cerr << "Cannot start calc\n";
        return 1;
    }
    check(std::fputs("1+1\n", a) >= 0 && std::fflush(a) == 0, "A gets 1+1");
    check(wait_for(file, "calc-session 2\nentry\t2\t1+1\t3c01a9c9\nend 1\n"), "A saved 1+1");

    // 2. B runs from start to end while A is still open.
    const std::string b = run_to_end(calc, file, folder, "b", "2+2\n:recover\n:reset\n:quit\n");
    std::cout << "--- B printed:\n" << b << "---\n";

    // 3. A goes on, then quits.
    check(std::fputs("3+3\n:quit\n", a) >= 0, "A gets 3+3");
    check(pclose(a) == 0, "A ends normally");
    std::cout << "--- A printed:\n" << read_file(folder / "a.out") << "---\n";

    // 4. Either 2+2 is in the file, or B said that it was not saved.
    const std::string saved = read_file(file);
    std::cout << "--- the file:\n" << saved << "---\n";
    check(contains(saved, "\t2+2\t") || contains(b, "Not saved: 1 calculation"),
          "2+2 is still in the file, or B said that it was not saved");

    // How it is done: only A, which opened the file first, writes it.
    check(contains(b, "Warning: another calc program is using the session file"),
          "B is told at the start that it cannot save");
    check(contains(b, "Error: :recover cannot be used") &&
              contains(b, "Error: :reset cannot be used"),
          "B cannot use :recover or :reset");
    check(contains(b,
                   "Not saved: 1 calculation from this run, because another calc program "
                   "is using"),
          "B says at the end that 2+2 was not saved");
    check(saved == "calc-session 2\nentry\t2\t1+1\t3c01a9c9\nentry\t6\t3+3\t240bba4b\nend 2\n",
          "both of A's results are saved");
    check(!fs::exists(folder / "session.txt.damaged-1"), "nothing was renamed");

    // 5. After A has quit, B can be started again and saves normally.
    const std::string b_again = run_to_end(calc, file, folder, "b_again", "4+4\n:quit\n");
    std::cout << "--- B, started again, printed:\n" << b_again << "---\n";
    check(!contains(b_again, "Warning") && contains(b_again, "Restored 2 calculations"),
          "B, started again, can save and restores A's results");
    check(read_file(file) ==
              "calc-session 2\nentry\t2\t1+1\t3c01a9c9\nentry\t6\t3+3\t240bba4b\n"
              "entry\t8\t4+4\t0010870c\nend 3\n",
          "B, started again, saved 4+4");

    if (failures > 0) {
        std::cout << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "two_programs passed\n";
    return 0;
}

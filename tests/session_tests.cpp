// Tests for the session file format, and for saving, restoring and recovering a session.

#include <sys/stat.h>  // mkfifo

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "calc/session/file_lock.hpp"
#include "calc/session/session.hpp"
#include "calc/session/session_file.hpp"
#include "test_files.hpp"

using namespace calc::session;
using calc::testing::read_file;
using calc::testing::TempDir;
using calc::testing::write_file;
namespace fs = std::filesystem;

namespace {

const std::string kTwoEntries = "calc-session 1\n7\t1+2*3\n9\t(1+2)*3\nend 2\n";

// The same file with a wrong result on line 3 (8 instead of 9).
const std::string kDamaged = "calc-session 1\n7\t1+2*3\n8\t(1+2)*3\nend 2\n";

}  // namespace

TEST_CASE("Session file: the format") {
    const std::vector<Entry> two = {{"1+2*3", 7}, {"(1+2)*3", 9}};
    CHECK(to_text(two) == kTwoEntries);
    CHECK(to_text({}) == "calc-session 1\nend 0\n");

    const Parsed parsed = parse_text(kTwoEntries);
    CHECK_FALSE(parsed.problem.has_value());
    CHECK(parsed.entries == two);
}

TEST_CASE("Session file: results are read back exactly") {
    // Each value is computed here in the same way as the calculator computes it.
    const std::vector<Entry> entries = {
        {"0.1+0.2", 0.1 + 0.2},          // written as 0.30000000000000004
        {"1/3", 1.0 / 3.0},              //
        {"-1e308*1.5", -1e308 * 1.5},    // close to the largest double
        {"1e-300/1e10", 1e-300 / 1e10},  // a subnormal result (rule N5)
        {"2 *\t3", 6},                   // a tab inside the expression
    };
    const std::string text = to_text(entries);
    CHECK(text.starts_with("calc-session 1\n0.30000000000000004\t0.1+0.2\n"));
    const Parsed parsed = parse_text(text);
    CHECK_FALSE(parsed.problem.has_value());
    CHECK(parsed.entries == entries);
}

TEST_CASE("Session file: every kind of damage is found") {
    struct Case {
        std::string text;
        std::string problem;
        std::size_t good_entries;  // entry lines that still pass their own checks
    };
    std::string too_many = "calc-session 1\n";
    for (int i = 0; i < 101; ++i) too_many += "1\t1\n";
    too_many += "end 101\n";

    const std::vector<Case> cases = {
        {"", "the file is empty", 0},
        {"calc-session 2\n7\t1+2*3\nend 1\n", "line 1 is not 'calc-session 1'", 1},
        {"calc-session 1\n7\t1+2*3\n9\t(1+2)*3\nend 2",
         "the last line has no line break (the file may have been cut short)", 2},
        {"calc-session 1\n7\t1+2*3\n9\t(1+2",
         "the last line has no line break (the file may have been cut short)", 1},
        {"calc-session 1\n7\t1+2*3\n9\t(1+2)*3\n",
         "the 'end' line is missing (the file may have been cut short)", 2},
        {"calc-session 1\n7\t1+2*3\nend 2\n",
         "line 3: should be 'end 1', the number of calculations above it", 1},
        {"calc-session 1\n7\t1+2*3\nend 1\n9\t(1+2)*3\nend 2\n",
         "line 3: 'end' must be the last line", 2},
        {"calc-session 1\n7 1+2*3\nend 1\n",
         "line 2: there is no tab between the result and the expression", 0},
        {"calc-session 1\nseven\t1+2*3\nend 1\n", "line 2: the result is not a valid number", 0},
        {"calc-session 1\n7\t1+2 junk\nend 1\n",
         "line 2: the expression is not valid: Unexpected text 'junk'", 0},
        {kDamaged, "line 3: the result does not match the expression", 1},
        {"calc-session 1\r\n7\t1+2*3\r\nend 1\r\n", "line 1 is not 'calc-session 1'", 0},
        {too_many, "more than 100 calculations", 101},
    };
    for (const Case& c : cases) {
        INFO("text: " << c.text);
        const Parsed parsed = parse_text(c.text);
        CHECK(parsed.problem.value_or("(no problem)") == c.problem);
        CHECK(parsed.entries.size() == c.good_entries);
    }
}

TEST_CASE("Session: saved after each calculation and restored after a restart") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    {
        Session session = Session::open(file);
        CHECK(session.saving());
        CHECK(session.history().empty());
        CHECK_FALSE(fs::exists(file));  // opening never creates the file

        CHECK(session.calculate("1+2*3").value == 7);
        CHECK(read_file(file) == "calc-session 1\n7\t1+2*3\nend 1\n");
        CHECK_FALSE(session.calculate("1+2 junk").value.has_value());  // errors are not saved
        CHECK_FALSE(session.calculate("1/0").value.has_value());
        CHECK(session.calculate("(1+2)*3").value == 9);
        CHECK(read_file(file) == kTwoEntries);
        CHECK_FALSE(fs::exists(dir.path() / "session.txt.tmp"));
    }
    const Session restarted = Session::open(file);
    CHECK(restarted.saving());
    CHECK(restarted.restored_count() == 2);
    const std::vector<Entry> expected = {{"1+2*3", 7}, {"(1+2)*3", 9}};
    CHECK(restarted.history() == expected);
}

TEST_CASE("Session: only the newest 100 calculations are kept") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    Session session = Session::open(file);
    for (int i = 1; i <= 101; ++i) REQUIRE(session.calculate(std::to_string(i)).value == i);
    REQUIRE(session.history().size() == kMaxHistory);
    CHECK(session.history().front().input == "2");
    CHECK(session.history().back().input == "101");
    CHECK(Session::open(file).history() == session.history());
}

TEST_CASE("Session: a damaged file is not changed until :recover or :reset") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, kDamaged);

    Session session = Session::open(file);
    REQUIRE(session.damaged());
    CHECK(session.problem() == "line 3: the result does not match the expression");
    CHECK(session.recoverable_count() == 1);
    CHECK(session.history().empty());

    const Calculation calculation = session.calculate("4*4");
    CHECK(calculation.value == 16);
    CHECK_FALSE(calculation.save_error.has_value());  // saving is not even tried
    CHECK(session.history().size() == 1);
    CHECK(read_file(file) == kDamaged);
    CHECK(Session::open(file).damaged());  // the next start finds the same problem
}

TEST_CASE("Session: :recover keeps the good old entries, then this run's") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, kDamaged);
    Session session = Session::open(file);
    REQUIRE(session.calculate("4*4").value == 16);

    const auto backup = session.recover();
    REQUIRE(backup.has_value());
    CHECK(*backup == dir.path() / "session.txt.damaged-1");
    CHECK(read_file(*backup) == kDamaged);  // the damaged file is kept, byte for byte
    CHECK(session.saving());
    const std::vector<Entry> expected = {{"1+2*3", 7}, {"4*4", 16}};
    CHECK(session.history() == expected);
    CHECK(Session::open(file).history() == expected);

    REQUIRE(session.calculate("5*5").value == 25);  // saving is on again
    CHECK(Session::open(file).history().size() == 3);
    CHECK_FALSE(session.recover().has_value());  // nothing is damaged any more
}

TEST_CASE("Session: :reset keeps only this run's, and never overwrites a backup") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(dir.path() / "session.txt.damaged-1", "an older backup\n");
    write_file(file, "not a session file\n");
    Session session = Session::open(file);
    REQUIRE(session.damaged());
    CHECK(session.problem() == "line 1 is not 'calc-session 1'");
    REQUIRE(session.calculate("3*3").value == 9);

    const auto backup = session.reset();
    REQUIRE(backup.has_value());
    CHECK(*backup == dir.path() / "session.txt.damaged-2");
    CHECK(read_file(*backup) == "not a session file\n");
    CHECK(read_file(dir.path() / "session.txt.damaged-1") == "an older backup\n");
    const std::vector<Entry> expected = {{"3*3", 9}};
    CHECK(Session::open(file).history() == expected);
}

TEST_CASE("Session: :recover and :reset do nothing when the file is fine") {
    TempDir dir;
    Session session = Session::open(dir.path() / "session.txt");
    REQUIRE(session.calculate("1+1").value == 2);
    CHECK_FALSE(session.recover().has_value());
    CHECK_FALSE(session.reset().has_value());
    CHECK(session.history().size() == 1);
    CHECK_FALSE(fs::exists(dir.path() / "session.txt.damaged-1"));
}

TEST_CASE("Session: a file that cannot be read counts as damaged") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    SECTION("a file over 1 MiB") {
        write_file(file, std::string(static_cast<std::size_t>(kMaxFileSize) + 1, '\n'));
        CHECK(Session::open(file).problem() == "the file is larger than 1 MiB");
    }
    SECTION("an empty file") {
        write_file(file, "");
        CHECK(Session::open(file).problem() == "the file is empty");
    }
    CHECK(Session::open(file).damaged());
}

TEST_CASE("Session: a folder is not a session file and is never changed") {
    TempDir dir;
    const fs::path folder = dir.path() / "session.txt";
    fs::create_directory(folder);
    write_file(folder / "inside.txt", "keep me\n");

    Session session = Session::open(folder);
    REQUIRE(session.not_a_file().has_value());
    CHECK(*session.not_a_file() == "a folder");
    CHECK_FALSE(session.saving());
    CHECK_FALSE(session.read_only());  // the lock was not even tried
    CHECK_FALSE(session.damaged());
    CHECK(session.history().empty());

    const Calculation calculation = session.calculate("1+1");
    CHECK(calculation.value == 2);
    CHECK_FALSE(calculation.save_error.has_value());  // saving is not even tried
    CHECK(session.unsaved_count() == 1);

    const auto reset = session.reset();
    REQUIRE_FALSE(reset.has_value());
    CHECK(reset.error() == "'" + folder.string() + "' is a folder, not a regular file");
    CHECK_FALSE(session.recover().has_value());

    CHECK(fs::is_directory(folder));
    CHECK(read_file(folder / "inside.txt") == "keep me\n");
    for (const char* name : {"session.txt.damaged-1", "session.txt.lock", "session.txt.tmp"}) {
        CHECK_FALSE(fs::exists(dir.path() / name));
    }
}

TEST_CASE("Session: other paths that are not regular files are left alone too") {
    TempDir dir;
    const fs::path path = dir.path() / "session.txt";
    SECTION("a symbolic link to a folder") {
        fs::create_directory(dir.path() / "real-folder");
        fs::create_directory_symlink(dir.path() / "real-folder", path);
        CHECK(Session::open(path).not_a_file() == "a folder");
    }
    SECTION("a named pipe") {
        // Reading a named pipe would wait for a writer forever; the session must not try.
        REQUIRE(mkfifo(path.c_str(), 0600) == 0);
        CHECK(Session::open(path).not_a_file() == "a named pipe");
    }
    CHECK_FALSE(fs::exists(dir.path() / "session.txt.lock"));
}

TEST_CASE("Session: :reset does not rename a damaged file that has become a folder") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, kDamaged);
    Session session = Session::open(file);
    REQUIRE(session.damaged());
    fs::remove(file);  // replaced while the program runs
    fs::create_directory(file);

    const auto reset = session.reset();
    REQUIRE_FALSE(reset.has_value());
    CHECK(reset.error() ==
          "'" + file.string() + "' is now a folder, not a regular file; nothing was renamed");
    CHECK(fs::is_directory(file));
    CHECK_FALSE(fs::exists(dir.path() / "session.txt.damaged-1"));
    CHECK(session.damaged());  // still paused, as before
}

TEST_CASE("Session: a failed save is reported, and the calculation still counts") {
    TempDir dir;
    fs::create_directory(dir.path() / "session.txt.tmp");  // so the temporary file cannot be made
    Session session = Session::open(dir.path() / "session.txt");
    REQUIRE(session.saving());
    const Calculation calculation = session.calculate("1+1");
    CHECK(calculation.value == 2);
    REQUIRE(calculation.save_error.has_value());
    CHECK(calculation.save_error->starts_with("cannot create '"));
    CHECK(session.history().size() == 1);
    CHECK(session.unsaved_count() == 1);
}

TEST_CASE("Session: a temporary file left over from a crash does not matter") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(dir.path() / "session.txt.tmp", "left over");
    Session session = Session::open(file);
    REQUIRE(session.calculate("2+2").value == 4);
    CHECK(read_file(file) == "calc-session 1\n4\t2+2\nend 1\n");
    CHECK_FALSE(fs::exists(dir.path() / "session.txt.tmp"));
}

TEST_CASE("FileLock: only one lock on a file at a time") {
    TempDir dir;
    const fs::path path = dir.path() / "x.lock";
    const fs::path other_path = dir.path() / "y.lock";
    {
        auto first = FileLock::acquire(path);
        REQUIRE(first.has_value());
        CHECK(fs::exists(path));
        const auto second = FileLock::acquire(path);
        REQUIRE_FALSE(second.has_value());
        CHECK(second.error().failure == FileLock::Failure::InUse);

        FileLock moved = std::move(*first);  // moving keeps the lock
        CHECK_FALSE(FileLock::acquire(path).has_value());

        auto other = FileLock::acquire(other_path);
        REQUIRE(other.has_value());
        moved = std::move(*other);  // releases x.lock, takes over y.lock
        CHECK(FileLock::acquire(path).has_value());
        CHECK_FALSE(FileLock::acquire(other_path).has_value());
    }
    CHECK(FileLock::acquire(other_path).has_value());  // released when destroyed
    CHECK(fs::exists(path));                           // the lock file itself stays
}

TEST_CASE("Session: a second session on the same file is read-only") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    Session first = Session::open(file);
    REQUIRE(first.calculate("1+1").value == 2);

    Session second = Session::open(file);
    CHECK(second.read_only());
    CHECK_FALSE(second.saving());
    REQUIRE(second.lock_problem().has_value());
    CHECK(second.lock_problem()->failure == FileLock::Failure::InUse);
    CHECK(second.restored_count() == 1);  // it still reads the file

    const Calculation calculation = second.calculate("2+2");
    CHECK(calculation.value == 4);
    CHECK_FALSE(calculation.save_error.has_value());  // saving is not even tried
    CHECK(second.unsaved_count() == 1);
    CHECK(read_file(file) == "calc-session 1\n2\t1+1\nend 1\n");
}

TEST_CASE("Session: two sessions on one file never lose a saved calculation silently") {
    // The two-window problem: A and B open the same file; B saves 2+2 and ends; then A saves
    // its own, older history, and 2+2 would disappear without a warning.
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    Session a = Session::open(file);
    REQUIRE(a.calculate("1+1").value == 2);
    bool b_said_saved = false;
    {
        Session b = Session::open(file);
        const Calculation calculation = b.calculate("2+2");
        REQUIRE(calculation.value == 4);
        b_said_saved = b.saving() && !calculation.save_error;
    }
    REQUIRE(a.calculate("3+3").value == 6);
    const std::vector<Entry> history = Session::open(file).history();
    const bool kept = std::ranges::find(history, Entry{"2+2", 4}) != history.end();
    CHECK((kept || !b_said_saved));
    const std::vector<Entry> expected = {{"1+1", 2}, {"3+3", 6}};
    CHECK(history == expected);
}

TEST_CASE("Session: :recover and :reset need the lock") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    write_file(file, kDamaged);
    Session writer = Session::open(file);
    Session reader = Session::open(file);
    REQUIRE(reader.read_only());
    CHECK(reader.damaged());
    CHECK_FALSE(reader.recover().has_value());
    CHECK_FALSE(reader.reset().has_value());
    CHECK(read_file(file) == kDamaged);
    CHECK_FALSE(fs::exists(dir.path() / "session.txt.damaged-1"));
    CHECK(writer.recover().has_value());  // the session with the lock can
}

TEST_CASE("Session: after the first session ends, the next one can save") {
    TempDir dir;
    const fs::path file = dir.path() / "session.txt";
    {
        Session first = Session::open(file);
        REQUIRE(first.calculate("1+1").value == 2);
        const Session second = Session::open(file);
        REQUIRE(second.read_only());
    }  // both end here, and the lock is released
    Session again = Session::open(file);
    CHECK_FALSE(again.read_only());
    REQUIRE(again.calculate("4+4").value == 8);
    CHECK(read_file(file) == "calc-session 1\n2\t1+1\n8\t4+4\nend 2\n");
}

TEST_CASE("Session: a lock file that cannot be created makes the session read-only") {
    TempDir dir;
    Session session = Session::open(dir.path() / "no-such-folder" / "session.txt");
    CHECK(session.read_only());
    REQUIRE(session.lock_problem().has_value());
    CHECK(session.lock_problem()->failure == FileLock::Failure::Error);
    CHECK(session.lock_problem()->message.starts_with("cannot open '"));
    CHECK(session.calculate("1+1").value == 2);
    CHECK(session.unsaved_count() == 1);
    CHECK_FALSE(fs::exists(dir.path() / "no-such-folder"));
}

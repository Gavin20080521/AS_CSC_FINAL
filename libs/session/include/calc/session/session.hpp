#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/error.hpp"
#include "calc/session/file_lock.hpp"
#include "calc/session/session_file.hpp"

namespace calc::session {

// What Session::calculate did with one line of input.
struct Calculation {
    expr::Result<double> value;             // the result, or why the input is not valid
    std::optional<std::string> save_error;  // set if the result could not be saved
};

// The history of one session, kept in memory and saved to a file after every successful
// calculation (docs/01-requirements.md, section 3.7).
//
// Only one program at a time may write a session file. open() first takes the lock on
// "<file>.lock" and keeps it until the Session is destroyed. A Session that cannot get the
// lock is read-only: it restores the history and calculates, but never writes a file.
//
// The file is always replaced as a whole: the new text goes to "<file>.tmp", which is then
// renamed to "<file>". A file that fails the checks when the session opens is never
// written to: saving pauses until the user chooses recover() or reset().
class Session {
  public:
    // Takes the lock if it can, then reads the session file, if there is one. Never
    // changes or creates the session file.
    static Session open(std::filesystem::path path);

    // Evaluates `input`. If that succeeds, adds it to the history (dropping the oldest entry
    // beyond kMaxHistory) and saves the history if saving() is true. Errors are not added.
    Calculation calculate(std::string_view input);

    const std::filesystem::path& path() const { return path_; }
    // Oldest first. While the file is damaged, only this run's calculations.
    const std::vector<Entry>& history() const { return history_; }
    // How many entries were read from the file when the session opened.
    std::size_t restored_count() const { return restored_count_; }

    // True if successful calculations are saved: this program holds the lock and the file
    // is not damaged.
    bool saving() const { return !read_only() && !damaged_; }
    // How many of this run's successful calculations are not in the file yet.
    std::size_t unsaved_count() const { return unsaved_count_; }

    // True if this program could not get the lock. Then it never writes; only starting it
    // again can change that.
    bool read_only() const { return !lock_.has_value(); }
    // Why it is read-only: another program holds the lock, or the lock file cannot be used.
    const std::optional<FileLock::Problem>& lock_problem() const { return lock_problem_; }

    // True if the file failed the checks when the session opened, until recover() or reset().
    bool damaged() const { return damaged_; }
    // Why the file cannot be used, for example "line 3: the result does not match the
    // expression". Empty when the file is not damaged.
    const std::string& problem() const { return problem_; }
    // How many entries in that file passed their own checks.
    std::size_t recoverable_count() const { return recoverable_.size(); }

    // Only while the file is damaged and this program holds the lock. Both first rename the
    // damaged file to "<file>.damaged-N", with the smallest N that is not used yet, then
    // save and resume saving. recover() keeps the good entries from the damaged file,
    // followed by this run's; reset() keeps only this run's. Return the new name of the
    // damaged file, or why it did not work.
    std::expected<std::filesystem::path, std::string> recover();
    std::expected<std::filesystem::path, std::string> reset();

  private:
    Session() = default;  // use open()

    std::expected<void, std::string> save() const;
    std::expected<std::filesystem::path, std::string> move_damaged_file_and_save(
        std::vector<Entry> entries);

    std::filesystem::path path_;
    std::optional<FileLock> lock_;  // held for the whole session, if it could be taken
    std::optional<FileLock::Problem> lock_problem_;
    std::vector<Entry> history_;
    std::size_t restored_count_ = 0;
    std::size_t unsaved_count_ = 0;
    bool damaged_ = false;
    std::string problem_;
    std::vector<Entry> recoverable_;  // the good entries of the damaged file
};

}  // namespace calc::session

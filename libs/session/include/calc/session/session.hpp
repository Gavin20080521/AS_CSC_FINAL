#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/error.hpp"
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
// The file is always replaced as a whole: the new text goes to "<file>.tmp", which is then
// renamed to "<file>". A file that fails the checks when the session opens is never
// written to: saving pauses until the user chooses recover() or reset().
class Session {
  public:
    // Reads the session file at `path`, if there is one. Never changes or creates a file.
    static Session open(std::filesystem::path path);

    // Evaluates `input`. If that succeeds, adds it to the history (dropping the oldest entry
    // beyond kMaxHistory) and saves the history, unless saving is paused. Errors are not
    // added.
    Calculation calculate(std::string_view input);

    const std::filesystem::path& path() const { return path_; }
    // Oldest first. While saving is paused, only this run's calculations.
    const std::vector<Entry>& history() const { return history_; }
    // How many entries were read from the file when the session opened.
    std::size_t restored_count() const { return restored_count_; }

    // True while the file that was there when the session opened cannot be used.
    bool saving_paused() const { return paused_; }
    // Why the file cannot be used, for example "line 3: the result does not match the
    // expression". Empty when saving is not paused.
    const std::string& problem() const { return problem_; }
    // How many entries in that file passed their own checks.
    std::size_t recoverable_count() const { return recoverable_.size(); }

    // Only while saving is paused. Both first rename the damaged file to
    // "<file>.damaged-N", with the smallest N that is not used yet, then save and resume
    // saving. recover() keeps the good entries from the damaged file, followed by this
    // run's; reset() keeps only this run's. Return the new name of the damaged file, or why
    // it did not work.
    std::expected<std::filesystem::path, std::string> recover();
    std::expected<std::filesystem::path, std::string> reset();

  private:
    Session() = default;  // use open()

    std::expected<void, std::string> save() const;
    std::expected<std::filesystem::path, std::string> move_damaged_file_and_save(
        std::vector<Entry> entries);

    std::filesystem::path path_;
    std::vector<Entry> history_;
    std::size_t restored_count_ = 0;
    bool paused_ = false;
    std::string problem_;
    std::vector<Entry> recoverable_;  // the good entries of the damaged file
};

}  // namespace calc::session

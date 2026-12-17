#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "calc/expr/display.hpp"
#include "calc/expr/error.hpp"
#include "calc/expr/evaluator.hpp"
#include "calc/expr/functions.hpp"
#include "calc/expr/trig.hpp"
#include "calc/expr/variables.hpp"
#include "calc/graph/window.hpp"
#include "calc/session/file_lock.hpp"
#include "calc/session/session_file.hpp"

namespace calc::session {

// What Session::calculate did with one line of input.
struct Calculation {
    // The line as calculated: Ans followed by the line if it starts with an operator (S7),
    // such as "Ans*2" for "*2", with a ')' for each '(' left open at the end of its
    // expression (S4, step 13), such as "2*(3+4)" for "2*(3+4", and otherwise the line
    // itself. The history keeps this text. The span of an error is a place in it.
    std::string input;
    expr::Result<double> value;             // the result, or why the input is not valid
    std::optional<std::string> save_error;  // set if the result could not be saved
    // True if the line ends with >Frac (step 11): the result is to be shown as a fraction.
    // The value is the same either way, and so are Ans and the history.
    bool as_fraction = false;
};

// The history of one session, its modes (the angle mode and the display mode), the window of its
// graphs, its variables and its functions, kept in memory and saved to a file after every
// successful calculation and every change of a mode, the window or a function
// (docs/01-requirements.md, section 3.7).
//
// Only one program at a time may write a session file. open() first takes the lock on
// "<file>.lock" and keeps it until the Session is destroyed. A Session that cannot get the
// lock is read-only: it restores the history and calculates, but never writes a file.
//
// The file is always replaced as a whole: the new text goes to "<file>.tmp", which is then
// renamed to "<file>". A file that fails the checks when the session opens is never
// written to: saving pauses until the user chooses recover() or reset().
//
// A path that exists but is not a regular file, such as a folder, is left completely alone:
// no lock, no reading, no writing, no renaming. The session only calculates.
class Session {
  public:
    // Takes the lock if it can, then reads the session file, if there is one. Never
    // changes or creates the session file. If the path is not a regular file, does neither
    // (see not_a_file()).
    static Session open(std::filesystem::path path);

    // Evaluates `line`, with Ans in front of it if it starts with an operator (S7) and the ')'
    // it leaves open added (S4), angles in angle_mode(), Ans equal to ans(), and variables()
    // and functions(). If that succeeds: stores the result if the line ends with "->" and a
    // variable (S8), adds the line to the history as it was calculated, such as "Ans*2" for
    // "*2" (dropping the oldest entry beyond kMaxHistory), and saves if saving() is true. An
    // error changes nothing.
    Calculation calculate(std::string_view line);

    // What calculate() calculates with: the angle mode, Ans, the variables and the functions as
    // they are now. For a table, which is not a calculation but uses the same ones.
    expr::Context context() const;

    // The value of Ans (R10): the result of the newest entry in history(), or 0 if the
    // history is empty. So after a restart it is the last result of the previous run; while
    // the file is damaged, history() and so Ans start again from this run.
    double ans() const { return history_.empty() ? 0 : history_.back().value; }

    // The unit of angles for calculate(): the one in the file (radians if the file has no
    // mode line), until set_angle_mode() changes it.
    expr::AngleMode angle_mode() const { return angle_mode_; }
    // Changes the angle mode for the following calculations. Saves it if saving() is true
    // and the file has a different one. Returns why saving failed, if it did.
    std::optional<std::string> set_angle_mode(expr::AngleMode mode);
    // True if the angle mode is not the one in the file: it was changed but not saved.
    bool angle_mode_unsaved() const { return angle_mode_ != saved_angle_mode_; }

    // How results are shown (docs/01-requirements.md, section 3.1): the display mode in the
    // file (NORMAL FLOAT if the file has no display mode lines), until set_display_mode()
    // changes it. calculate() does not use it: its results are always the exact values.
    expr::DisplayMode display_mode() const { return display_mode_; }
    // Like set_angle_mode(): changes the display mode, and saves it if saving() is true and
    // the file has a different one. Returns why saving failed, if it did.
    std::optional<std::string> set_display_mode(expr::DisplayMode mode);
    // True if the display mode is not the one in the file: it was changed but not saved.
    bool display_mode_unsaved() const { return display_mode_ != saved_display_mode_; }

    // The part of the plane that graphs show (rule G2, step 17): the window in the file, or the
    // standard one, -10 to 10, until set_window() changes it.
    const graph::Window& window() const { return window_; }
    // Like set_angle_mode(): changes the window, which must have no window_problem(), and saves it
    // if saving() is true and the file has a different one. Returns why saving failed, if it did.
    std::optional<std::string> set_window(const graph::Window& window);
    // True if the window is not the one in the file: it was changed but not saved.
    bool window_unsaved() const { return window_ != saved_window_; }

    // The variables that have a value (R11), A to Z, then a to z: the ones in the file, and
    // the ones stored since. While the file is damaged, only the ones stored in this run.
    const expr::Variables& variables() const { return variables_; }

    // The functions that are defined (R12), Y1 to Y9, then Y0: the ones in the file, with the
    // changes made since. While the file is damaged, only the ones defined in this run.
    const expr::Functions& functions() const { return functions_; }
    // Defines the function Y1 to Y9 or Y0 that `digit` names, or replaces it. Like a mode, it
    // is saved if saving() is true and the file has a different one. Not a calculation: Ans and
    // the history stay the same. Returns why saving failed, if it did.
    std::optional<std::string> set_function(char digit, expr::Function function);
    // Deletes a function, and saves that in the same way.
    std::optional<std::string> delete_function(char digit);
    // The digits of the functions that are not the same in the file: defined, changed or
    // deleted, but not saved.
    std::vector<char> unsaved_functions() const;

    const std::filesystem::path& path() const { return path_; }
    // Oldest first. While the file is damaged, only this run's calculations.
    const std::vector<Entry>& history() const { return history_; }
    // How many entries were read from the file when the session opened.
    std::size_t restored_count() const { return restored_count_; }

    // True if successful calculations are saved: this program holds the lock and the file
    // is not damaged.
    bool saving() const { return lock_.has_value() && !damaged_; }
    // How many of this run's successful calculations are not in the file yet.
    std::size_t unsaved_count() const { return unsaved_count_; }

    // Set if the path exists but is not a regular file: what it is instead, for example
    // "a folder". Then the session never takes the lock and never reads, writes or renames
    // anything; it only calculates, and recover() and reset() refuse.
    const std::optional<std::string>& not_a_file() const { return not_a_file_; }

    // True if this program tried to get the lock and could not. Then it never writes; only
    // starting it again can change that.
    bool read_only() const { return lock_problem_.has_value(); }
    // Why it is read-only: another program holds the lock, or the lock file cannot be used.
    const std::optional<FileLock::Problem>& lock_problem() const { return lock_problem_; }

    // True if the file failed the checks when the session opened, until recover() or reset().
    bool damaged() const { return damaged_; }
    // Why the file cannot be used, for example "line 3: the checksum does not match".
    // Empty when the file is not damaged.
    const std::string& problem() const { return problem_; }
    // How many entries, variables and functions in that file passed their own checks.
    std::size_t recoverable_count() const { return recoverable_.size(); }
    std::size_t recoverable_variable_count() const { return recoverable_variables_.size(); }
    std::size_t recoverable_function_count() const { return recoverable_functions_.size(); }

    // Only while the file is damaged and this program holds the lock. Both first rename the
    // damaged file to "<file>.damaged-N", with the smallest N that is not used yet, then
    // save and resume saving. recover() keeps the good entries, variables and functions from
    // the damaged file, followed by this run's (a variable or a function that both have is this
    // run's); reset() keeps only this run's. Return the new name of the damaged file, or why it
    // did not work. Neither renames anything that is not a regular file at that moment.
    std::expected<std::filesystem::path, std::string> recover();
    std::expected<std::filesystem::path, std::string> reset();

  private:
    Session() = default;  // use open()

    std::expected<void, std::string> save();
    std::optional<std::string> save_changes();
    std::expected<std::filesystem::path, std::string> move_damaged_file_and_save(
        std::vector<Entry> entries, expr::Variables variables, expr::Functions functions);

    std::filesystem::path path_;
    std::optional<std::string> not_a_file_;  // what the path is, if not a regular file
    std::optional<FileLock> lock_;           // held for the whole session, if it could be taken
    std::optional<FileLock::Problem> lock_problem_;
    std::vector<Entry> history_;
    std::size_t restored_count_ = 0;
    std::size_t unsaved_count_ = 0;
    expr::AngleMode angle_mode_ = expr::AngleMode::Radians;
    expr::AngleMode saved_angle_mode_ = expr::AngleMode::Radians;  // the one in the file
    expr::DisplayMode display_mode_{};
    expr::DisplayMode saved_display_mode_{};  // the one in the file
    graph::Window window_{};
    graph::Window saved_window_{};  // the one in the file
    expr::Variables variables_;
    expr::Functions functions_;
    expr::Functions saved_functions_;  // the ones in the file
    bool damaged_ = false;
    std::string problem_;
    std::vector<Entry> recoverable_;         // the good entries of the damaged file
    expr::Variables recoverable_variables_;  // and its good variables
    expr::Functions recoverable_functions_;  // and its good functions
};

}  // namespace calc::session

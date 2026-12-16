#include "calc/session/session.hpp"

#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <ios>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "calc/expr/ans.hpp"
#include "calc/expr/evaluator.hpp"
#include "calc/expr/parentheses.hpp"

namespace calc::session {
namespace {

namespace fs = std::filesystem;

constexpr int kMaxBackups = 1000;  // "<file>.damaged-1" to "<file>.damaged-1000"

constexpr std::string_view kNoWriteAccess =
    "this program has no write access to the session file (it does not hold the lock)";

// Keeps only the newest kMaxHistory entries.
void drop_oldest(std::vector<Entry>& entries) {
    if (entries.size() > kMaxHistory) {
        const auto excess = static_cast<std::ptrdiff_t>(entries.size() - kMaxHistory);
        entries.erase(entries.begin(), entries.begin() + excess);
    }
}

// What `path` is, if it exists but is not a regular file: "a folder", "a device", ...
// std::nullopt for a regular file, for a path that does not exist, and for one that cannot
// be checked (those are handled by reading or renaming, which report the error).
std::optional<std::string> not_a_regular_file(const fs::path& path) {
    std::error_code error;
    switch (fs::status(path, error).type()) {  // follows symbolic links
        case fs::file_type::regular:
        case fs::file_type::not_found:
        case fs::file_type::none:
        case fs::file_type::unknown:
            return std::nullopt;
        case fs::file_type::directory:
            return "a folder";
        case fs::file_type::fifo:
            return "a named pipe";
        case fs::file_type::socket:
            return "a socket";
        case fs::file_type::block:
        case fs::file_type::character:
            return "a device";
        default:
            return "a special file";
    }
}

// Reads the whole file, or says why it cannot be used.
std::expected<std::string, std::string> read_file(const fs::path& path) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) {
        if (error) return std::unexpected("the file cannot be checked: " + error.message());
        return std::unexpected("the path is not a regular file");
    }
    const std::uintmax_t size = fs::file_size(path, error);
    if (error) return std::unexpected("the file cannot be checked: " + error.message());
    if (size > kMaxFileSize) return std::unexpected("the file is larger than 1 MiB");

    std::ifstream in(path, std::ios::binary);
    if (!in) return std::unexpected("the file cannot be opened for reading");
    std::string text(static_cast<std::size_t>(size), '\0');
    in.read(text.data(), static_cast<std::streamsize>(size));
    if (in.gcount() != static_cast<std::streamsize>(size)) {
        return std::unexpected("the file could not be read completely");
    }
    return text;
}

// Writes `text` to "<path>.tmp", then renames that file to `path`. Renaming replaces the
// old file in one step, so after a crash there is either the old file or the new one,
// never a mix of the two. (There is no fsync, so a power cut can still lose the last save.)
std::expected<void, std::string> write_whole_file(const fs::path& path, std::string_view text) {
    fs::path temporary = path;
    temporary += ".tmp";
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    if (!out) return std::unexpected(std::format("cannot create '{}'", temporary.string()));
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();

    std::error_code error;
    if (!out) {
        fs::remove(temporary, error);
        return std::unexpected(std::format("cannot write '{}'", temporary.string()));
    }
    fs::rename(temporary, path, error);
    if (error) {
        const std::string reason = error.message();
        fs::remove(temporary, error);
        return std::unexpected(std::format("cannot replace '{}': {}", path.string(), reason));
    }
    return {};
}

// The first "<path>.damaged-N" (N = 1, 2, ...) that does not exist yet.
std::expected<fs::path, std::string> unused_backup_name(const fs::path& path) {
    for (int n = 1; n <= kMaxBackups; ++n) {
        fs::path candidate = path;
        candidate += std::format(".damaged-{}", n);
        std::error_code error;
        const bool exists = fs::exists(candidate, error);
        if (error) {
            return std::unexpected(
                std::format("cannot check '{}': {}", candidate.string(), error.message()));
        }
        if (!exists) return candidate;
    }
    return std::unexpected(
        std::format("there are already {} backups of '{}'", kMaxBackups, path.string()));
}

}  // namespace

Session Session::open(std::filesystem::path path) {
    Session session;
    session.path_ = std::move(path);

    // A folder (or a device, a named pipe, ...) is not a session file. Leave it completely
    // alone: renaming it as a "damaged file" would move the user's folder away.
    if (std::optional<std::string> kind = not_a_regular_file(session.path_)) {
        session.not_a_file_ = std::move(kind);
        return session;  // no lock, no reading; it only calculates
    }

    // Take the lock before reading the file. While this program holds it, no other calc
    // program writes the file, so the history read below stays the same as the file.
    fs::path lock_file = session.path_;
    lock_file += ".lock";
    if (std::expected<FileLock, FileLock::Problem> lock = FileLock::acquire(lock_file)) {
        session.lock_ = std::move(*lock);
    } else {
        session.lock_problem_ = lock.error();  // read-only: this session never writes
    }

    std::error_code error;
    if (fs::status(session.path_, error).type() == fs::file_type::not_found) {
        return session;  // nothing saved yet: a new, empty session
    }
    // Everything else, including an error while checking the path, goes through read_file.
    Parsed parsed;
    if (std::expected<std::string, std::string> text = read_file(session.path_)) {
        parsed = parse_text(*text);
    } else {
        parsed.problem = text.error();
    }

    // The modes are used even when the file is damaged (see Parsed::angle_mode). The entries,
    // the variables and the functions are not: they wait for recover() or reset().
    session.angle_mode_ = parsed.angle_mode;
    session.saved_angle_mode_ = parsed.angle_mode;
    session.display_mode_ = parsed.display_mode;
    session.saved_display_mode_ = parsed.display_mode;
    if (parsed.problem) {
        session.damaged_ = true;  // never write over a file that failed the checks
        session.problem_ = std::move(*parsed.problem);
        session.recoverable_ = std::move(parsed.entries);
        session.recoverable_variables_ = std::move(parsed.variables);
        session.recoverable_functions_ = std::move(parsed.functions);
    } else {
        session.history_ = std::move(parsed.entries);
        session.restored_count_ = session.history_.size();
        session.variables_ = std::move(parsed.variables);
        session.functions_ = std::move(parsed.functions);
        session.saved_functions_ = session.functions_;
    }
    return session;
}

expr::Context Session::context() const {
    return expr::Context{
        .angle_mode = angle_mode_, .ans = ans(), .variables = variables_, .functions = functions_};
}

Calculation Session::calculate(std::string_view line) {
    // S7 and S4, as on a TI-84: "*2" is calculated as "Ans*2", and "2*(3+4" as "2*(3+4)".
    const std::string input = expr::close_parentheses(expr::with_ans(line));
    const expr::Result<expr::LineValue> result = expr::evaluate_line(input, context());
    if (!result) {  // an error changes nothing: no variable, no history
        return Calculation{input, std::unexpected(result.error()), std::nullopt, false};
    }

    // S8: the value is stored only now that the whole line has worked, so "1/0->A" keeps A.
    if (result->store_into) variables_[*result->store_into] = result->value;
    history_.push_back(Entry{input, result->value});
    drop_oldest(history_);
    ++unsaved_count_;
    Calculation calculation{input, result->value, std::nullopt, result->as_fraction};
    if (saving()) {
        if (std::expected<void, std::string> saved = save(); !saved) {
            calculation.save_error = saved.error();
        }
    }
    return calculation;
}

std::optional<std::string> Session::set_angle_mode(expr::AngleMode mode) {
    angle_mode_ = mode;
    return save_changes();
}

std::optional<std::string> Session::set_display_mode(expr::DisplayMode mode) {
    display_mode_ = mode;
    return save_changes();
}

std::optional<std::string> Session::set_function(char digit, expr::Function function) {
    functions_[digit] = std::move(function);
    return save_changes();
}

std::optional<std::string> Session::delete_function(char digit) {
    functions_.erase(digit);
    return save_changes();
}

std::vector<char> Session::unsaved_functions() const {
    // "" for a function that is not defined: the text of a function is never empty.
    const auto text = [](const expr::Functions& functions, char digit) -> std::string_view {
        const auto found = functions.find(digit);
        return found == functions.end() ? "" : std::string_view(found->second.text);
    };
    std::vector<char> digits;
    for (const char digit : std::string_view("1234567890")) {
        if (text(functions_, digit) != text(saved_functions_, digit)) digits.push_back(digit);
    }
    return digits;
}

// After a mode or a function has changed: saves if this program saves and one of them differs
// from the file's. Returns why saving failed, if it did.
std::optional<std::string> Session::save_changes() {
    const bool changed =
        angle_mode_unsaved() || display_mode_unsaved() || !unsaved_functions().empty();
    if (!saving() || !changed) return std::nullopt;
    if (std::expected<void, std::string> saved = save(); !saved) return saved.error();
    return std::nullopt;
}

std::expected<std::filesystem::path, std::string> Session::recover() {
    std::vector<Entry> entries = recoverable_;
    entries.insert(entries.end(), history_.begin(), history_.end());
    expr::Variables variables = recoverable_variables_;
    for (const auto& [name, value] : variables_) variables[name] = value;  // this run's are newer
    expr::Functions functions = recoverable_functions_;
    for (const auto& [digit, function] : functions_) functions[digit] = function;
    return move_damaged_file_and_save(std::move(entries), std::move(variables),
                                      std::move(functions));
}

std::expected<std::filesystem::path, std::string> Session::reset() {
    return move_damaged_file_and_save(history_, variables_, functions_);
}

std::expected<void, std::string> Session::save() {
    // Every write goes through save() or move_damaged_file_and_save(); both need the lock.
    if (!lock_) return std::unexpected(std::string(kNoWriteAccess));
    std::expected<void, std::string> written = write_whole_file(
        path_, to_text(history_, angle_mode_, display_mode_, variables_, functions_));
    if (written) {  // the whole history, the modes, the variables and the functions are saved
        unsaved_count_ = 0;
        saved_angle_mode_ = angle_mode_;
        saved_display_mode_ = display_mode_;
        saved_functions_ = functions_;
    }
    return written;
}

std::expected<std::filesystem::path, std::string> Session::move_damaged_file_and_save(
    std::vector<Entry> entries, expr::Variables variables, expr::Functions functions) {
    if (not_a_file_) {
        return std::unexpected(
            std::format("'{}' is {}, not a regular file", path_.string(), *not_a_file_));
    }
    if (!lock_) return std::unexpected(std::string(kNoWriteAccess));
    if (!damaged_) return std::unexpected("the session file is not damaged");
    // The path may have changed since the session opened. Only a regular file is renamed.
    if (std::optional<std::string> kind = not_a_regular_file(path_)) {
        return std::unexpected(std::format(
            "'{}' is now {}, not a regular file; nothing was renamed", path_.string(), *kind));
    }

    const std::expected<fs::path, std::string> backup = unused_backup_name(path_);
    if (!backup) return std::unexpected(backup.error());
    std::error_code error;
    fs::rename(path_, *backup, error);
    if (error) {
        return std::unexpected(std::format("cannot rename '{}' to '{}': {}", path_.string(),
                                           backup->string(), error.message()));
    }

    // The damaged file is kept under its new name, so from now on saving is safe again.
    damaged_ = false;
    problem_.clear();
    recoverable_.clear();
    recoverable_variables_.clear();
    recoverable_functions_.clear();
    history_ = std::move(entries);
    drop_oldest(history_);
    variables_ = std::move(variables);
    functions_ = std::move(functions);
    if (std::expected<void, std::string> saved = save(); !saved) {
        return std::unexpected(std::format("the damaged file is now '{}', but saving failed: {}",
                                           backup->string(), saved.error()));
    }
    return *backup;
}

}  // namespace calc::session

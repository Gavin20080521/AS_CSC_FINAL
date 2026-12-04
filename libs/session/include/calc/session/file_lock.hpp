#pragma once

#include <expected>
#include <filesystem>
#include <string>

namespace calc::session {

// An exclusive lock on a lock file. At most one FileLock on a given file exists at a time,
// in this program or in any other: a second acquire() fails at once instead of waiting.
// The lock is held until the FileLock is destroyed. The operating system also releases it
// when the program ends, even after a crash, so a lock is never left behind.
// POSIX only (macOS, Linux): it uses flock().
class FileLock {
  public:
    enum class Failure {
        InUse,  // another FileLock holds the lock, usually in another calc program
        Error,  // the lock file could not be opened or locked
    };
    struct Problem {
        Failure failure;
        std::string message;  // what went wrong, as an English phrase for the user
    };

    // Opens the file at `path`, creating it if needed, and locks it without waiting.
    static std::expected<FileLock, Problem> acquire(const std::filesystem::path& path);

    FileLock(FileLock&& other) noexcept;
    FileLock& operator=(FileLock&& other) noexcept;
    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;
    ~FileLock();

  private:
    explicit FileLock(int descriptor) : descriptor_(descriptor) {}
    void release() noexcept;

    int descriptor_ = -1;  // the open lock file; -1 when this object holds no lock
};

}  // namespace calc::session

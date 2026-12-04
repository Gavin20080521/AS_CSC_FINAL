#include "calc/session/file_lock.hpp"

#if defined(_WIN32)
#error "FileLock uses flock(), which needs a POSIX system such as macOS or Linux"
#endif

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <cerrno>
#include <format>
#include <system_error>
#include <utility>

namespace calc::session {

std::expected<FileLock, FileLock::Problem> FileLock::acquire(const std::filesystem::path& path) {
    // O_CLOEXEC: programs started by this one do not inherit the lock.
    const int descriptor = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (descriptor == -1) {
        const int error = errno;
        return std::unexpected(
            Problem{Failure::Error, std::format("cannot open '{}': {}", path.string(),
                                                std::generic_category().message(error))});
    }
    // LOCK_EX: nobody else may hold it at the same time. LOCK_NB: fail at once, do not wait.
    if (::flock(descriptor, LOCK_EX | LOCK_NB) == -1) {
        const int error = errno;
        ::close(descriptor);
        if (error == EWOULDBLOCK) {
            return std::unexpected(Problem{Failure::InUse, "another program holds the lock"});
        }
        return std::unexpected(
            Problem{Failure::Error, std::format("cannot lock '{}': {}", path.string(),
                                                std::generic_category().message(error))});
    }
    return FileLock(descriptor);
}

FileLock::FileLock(FileLock&& other) noexcept : descriptor_(std::exchange(other.descriptor_, -1)) {}

FileLock& FileLock::operator=(FileLock&& other) noexcept {
    if (this != &other) {
        release();
        descriptor_ = std::exchange(other.descriptor_, -1);
    }
    return *this;
}

FileLock::~FileLock() { release(); }

void FileLock::release() noexcept {
    // Closing the file releases the lock. The lock file itself is kept on purpose: if it were
    // deleted, two programs could end up locking two different files with the same name.
    if (descriptor_ != -1) {
        ::close(descriptor_);
        descriptor_ = -1;
    }
}

}  // namespace calc::session

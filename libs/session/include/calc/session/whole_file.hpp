#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace calc::session {

// Writes `text` to the file `path`, in place of what was there. First it writes "<path>.tmp",
// then it renames that file to `path`. Renaming replaces the old file in one step, so nobody ever
// sees half of the new one, and after a crash there is either the old file or the new one, never
// a mix of the two. (There is no fsync, so a power cut can still lose the last text.) Returns why
// it did not work, such as "cannot create '<path>.tmp'".
std::expected<void, std::string> write_whole_file(const std::filesystem::path& path,
                                                  std::string_view text);

}  // namespace calc::session

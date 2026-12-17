#pragma once

#include <expected>
#include <filesystem>
#include <functional>
#include <string>

namespace calc::cli {

// Shows a file to the user with the program that the system uses for it, such as the browser for
// a page. Returns why it did not work.
using OpenFile = std::function<std::expected<void, std::string>(const std::filesystem::path&)>;

// Does that with `open` on macOS, and with `xdg-open` on Linux. POSIX only.
std::expected<void, std::string> open_with_system(const std::filesystem::path& path);

}  // namespace calc::cli

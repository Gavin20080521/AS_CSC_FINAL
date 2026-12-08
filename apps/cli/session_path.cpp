#include "session_path.hpp"

namespace calc::cli {

std::expected<std::filesystem::path, std::string> default_session_path(
    std::string_view home, std::string_view xdg_data_home) {
    namespace fs = std::filesystem;
    if (fs::path(xdg_data_home).is_absolute()) {
        return fs::path(xdg_data_home) / "calc" / "session.txt";
    }
    if (fs::path(home).is_absolute()) {
        return fs::path(home) / ".local" / "share" / "calc" / "session.txt";
    }
    return std::unexpected(std::string("HOME is not set to an absolute path"));
}

std::string display_path(const std::filesystem::path& path, std::string_view home) {
    std::string text = path.string();
    // "/Users/me/" is the same folder as "/Users/me".
    while (home.size() > 1 && home.back() == '/') home.remove_suffix(1);
    if (home.size() < 2 || home.front() != '/') return text;  // empty, relative or "/"
    if (text == home) return "~";
    // "/Users/me/x" is inside "/Users/me", but "/Users/meg/x" is not.
    if (text.starts_with(home) && text[home.size()] == '/') return "~" + text.substr(home.size());
    return text;
}

}  // namespace calc::cli

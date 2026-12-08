#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace calc::cli {

// Where the session file is when calc starts without --session. There is one file for each
// user, wherever calc is started:
//   $XDG_DATA_HOME/calc/session.txt      when XDG_DATA_HOME is an absolute path
//   $HOME/.local/share/calc/session.txt  otherwise
// An empty or relative XDG_DATA_HOME is ignored, as the XDG Base Directory Specification
// says. main() reads the two values from the environment and passes them in, so tests can
// try any values without changing the environment. Fails when HOME is not an absolute path
// either.
std::expected<std::filesystem::path, std::string> default_session_path(
    std::string_view home, std::string_view xdg_data_home);

// How messages show `path`: when it is inside the home folder `home`, that part is written
// as "~", for example ~/.local/share/calc/session.txt. Other paths, relative paths among
// them, are shown as they are; so are all paths when `home` is empty or "/".
std::string display_path(const std::filesystem::path& path, std::string_view home);

}  // namespace calc::cli

// Tests for where the session file is by default, and how messages show paths.

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>

#include "session_path.hpp"

using calc::cli::display_path;

namespace {

// The default path as text, or "error: <message>".
std::string default_for(std::string_view home, std::string_view xdg_data_home) {
    const auto path = calc::cli::default_session_path(home, xdg_data_home);
    return path ? path->string() : "error: " + path.error();
}

}  // namespace

TEST_CASE("default_session_path: one file per user, under HOME") {
    CHECK(default_for("/Users/me", "") == "/Users/me/.local/share/calc/session.txt");
    CHECK(default_for("/Users/me/", "") == "/Users/me/.local/share/calc/session.txt");
}

TEST_CASE("default_session_path: XDG_DATA_HOME counts only when it is an absolute path") {
    CHECK(default_for("/Users/me", "/data") == "/data/calc/session.txt");
    CHECK(default_for("", "/data") == "/data/calc/session.txt");  // then HOME is not needed
    CHECK(default_for("/Users/me", "data") == "/Users/me/.local/share/calc/session.txt");
}

TEST_CASE("default_session_path: without an absolute HOME there is no default") {
    CHECK(default_for("", "") == "error: HOME is not set to an absolute path");
    CHECK(default_for("me", "") == "error: HOME is not set to an absolute path");
    CHECK(default_for("", "data") == "error: HOME is not set to an absolute path");
}

TEST_CASE("display_path: the home folder is written as ~") {
    CHECK(display_path("/Users/me/.local/share/calc/session.txt", "/Users/me") ==
          "~/.local/share/calc/session.txt");
    CHECK(display_path("/Users/me/Desktop/u3.txt", "/Users/me/") == "~/Desktop/u3.txt");
    CHECK(display_path("/Users/me", "/Users/me") == "~");
}

TEST_CASE("display_path: other paths are shown as they are") {
    CHECK(display_path("/Users/meg/x.txt", "/Users/me") == "/Users/meg/x.txt");  // not inside
    CHECK(display_path("/tmp/x.txt", "/Users/me") == "/tmp/x.txt");
    CHECK(display_path("calc-session.txt", "/Users/me") == "calc-session.txt");  // relative
    CHECK(display_path("/Users/me/x.txt", "") == "/Users/me/x.txt");             // no home folder
    CHECK(display_path("/etc/x.txt", "/") == "/etc/x.txt");             // HOME=/ shortens nothing
    CHECK(display_path("/Users/me/x.txt", "me") == "/Users/me/x.txt");  // relative HOME
}

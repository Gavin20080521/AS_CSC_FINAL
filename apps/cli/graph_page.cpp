#include "graph_page.hpp"

#include <format>
#include <system_error>
#include <utility>

#include "calc/session/crc32.hpp"
#include "calc/session/whole_file.hpp"

namespace calc::cli {
namespace {

// Every second the page reads graph.js, one short line such as `drawn("8239759f")`, and takes the
// new picture only if the number is another one. (Loading the whole picture each time worked,
// too, but the browser needed 0.24 MB more each time and did not give it back.) The text after
// the ? does not matter to a file; it makes the browser read the file again. A page in the
// background does not look; it does when the user comes back to it.
constexpr std::string_view kPage = R"(<!doctype html>
<html lang="en">
<meta charset="utf-8">
<title>calc: graph</title>
<style>
  body { margin: 0; background: #f9f9f9; }
  img { display: block; margin: auto; max-width: 100vw; max-height: 100vh; }
</style>
<img id="graph" alt="The last graph that calc drew">
<script>
  let shown = "";
  function drawn(number) {
    if (number === shown) return;
    shown = number;
    document.getElementById("graph").src = "graph.svg?" + number;
  }
  function look() {
    if (document.hidden) return;
    const script = document.createElement("script");
    script.onload = script.onerror = () => script.remove();
    script.src = "graph.js?" + Date.now();
    document.head.append(script);
  }
  look();
  setInterval(look, 1000);
  document.addEventListener("visibilitychange", look);
</script>
</html>
)";

}  // namespace

GraphPage::GraphPage(std::filesystem::path folder, OpenFile open)
    : folder_(std::move(folder)), open_(std::move(open)) {}

std::expected<void, std::string> GraphPage::write(const std::filesystem::path& path,
                                                  std::string_view text) const {
    std::error_code error;
    std::filesystem::create_directories(folder_, error);
    if (error) {
        return std::unexpected(
            std::format("cannot create the folder '{}': {}", folder_.string(), error.message()));
    }
    return session::write_whole_file(path, text);
}

std::expected<void, std::string> GraphPage::draw(std::string_view svg) {
    // The picture first: when the page sees the new number, the new picture is there.
    if (std::expected<void, std::string> written = write(picture(), svg); !written) return written;
    return write(folder_ / "graph.js", std::format("drawn(\"{:08x}\")\n", session::crc32(svg)));
}

std::expected<void, std::string> GraphPage::open() {
    if (std::expected<void, std::string> written = write(page(), kPage); !written) return written;
    std::expected<void, std::string> result = open_(page());
    if (result) opened_ = true;
    return result;
}

}  // namespace calc::cli

#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

#include "open_file.hpp"

namespace calc::cli {

// The page in the browser that shows the last graph (choice A1 of step 17; rule G5 in
// docs/01-requirements.md, section 3.10). Three files in one folder: graph.svg, the picture, which
// every :graph replaces; graph.js, its number, which changes with the picture; and graph.html,
// which shows the picture and looks at the number every second. So the page is opened once, and
// then it goes along with calc, instead of one more tab for each graph.
class GraphPage {
  public:
    // `folder` need not exist yet. It is empty if there is no place for the files. `open` shows
    // the page to the user; it is empty if nobody is at a terminal, and then the page is never
    // opened and only the picture is written.
    GraphPage(std::filesystem::path folder, OpenFile open);

    bool has_folder() const { return !folder_.empty(); }
    std::filesystem::path picture() const { return folder_ / "graph.svg"; }
    std::filesystem::path page() const { return folder_ / "graph.html"; }

    // Puts `svg` in the picture, so that an open page shows it. Returns why that did not work.
    std::expected<void, std::string> draw(std::string_view svg);

    bool can_open() const { return static_cast<bool>(open_); }
    // Whether open() has worked since calc started.
    bool opened() const { return opened_; }
    // Writes the page and opens it.
    std::expected<void, std::string> open();

  private:
    std::expected<void, std::string> write(const std::filesystem::path& path,
                                           std::string_view text) const;

    std::filesystem::path folder_;
    OpenFile open_;
    bool opened_ = false;
};

}  // namespace calc::cli

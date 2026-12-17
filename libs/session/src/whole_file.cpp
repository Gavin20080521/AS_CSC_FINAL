#include "calc/session/whole_file.hpp"

#include <format>
#include <fstream>
#include <ios>
#include <system_error>

namespace calc::session {

namespace fs = std::filesystem;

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

}  // namespace calc::session

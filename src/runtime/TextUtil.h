#pragma once
#include <cctype>
#include <filesystem>
#include <string>
#include <string_view>

namespace AnimationInjector::TextUtil {
// ASCII lower case: names the game compares without case (graph nodes, files, ids).
inline std::string Lower(std::string_view text) {
    std::string out(text);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
// A path as UTF-8 text, for logs and declaration sources. path::string() converts to the ANSI code
// page and throws for a character that page cannot hold (a Korean mod folder on an English Windows).
inline std::string Path(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}
}  // namespace AnimationInjector::TextUtil

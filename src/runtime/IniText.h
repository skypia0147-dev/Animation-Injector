#pragma once
#include <string>
#include <string_view>

// Writing one value into the text of an INI file (the settings page, Settings.h): every other line, its comments and
// its line endings stay as they are. The line changed is the one GetPrivateProfileString reads, the key's first
// in the section's first occurrence. The text is UTF-8, which WritePrivateProfileString would pass through the
// system code page.
namespace AnimationInjector::IniText {
inline std::string_view Trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}
inline bool Same(std::string_view a, std::string_view b) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
}
// A key the section lacks goes after the section's last line, a section the file lacks at its end.
inline void Set(std::string& text, std::string_view section, std::string_view key, std::string_view value) {
    const std::string eol = text.empty() || text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    const auto line = std::string(key) + " = " + std::string(value);
    bool inside = false, seen = false;
    std::size_t last = 0;  // the end of the section's last line with something on it
    for (std::size_t begin = text.starts_with("\xEF\xBB\xBF") ? 3 : 0; begin < text.size();) {
        auto end = text.find('\n', begin);
        if (end == std::string::npos) end = text.size();
        const auto stop = end > begin && text[end - 1] == '\r' ? end - 1 : end;
        const auto content = Trim(std::string_view(text).substr(begin, stop - begin));
        if (content.starts_with('[')) {
            if (seen) break;
            inside = seen = content.ends_with(']') && Same(Trim(content.substr(1, content.size() - 2)), section);
        } else if (inside && !content.starts_with(';')) {
            const auto equals = content.find('=');
            if (equals != std::string_view::npos && Same(Trim(content.substr(0, equals)), key)) {
                text.replace(begin, stop - begin, line);
                return;
            }
        }
        if (inside && !content.empty()) last = stop;
        begin = end + 1;
    }
    if (seen) {
        text.insert(last, eol + line);
        return;
    }
    if (!text.empty() && !text.ends_with('\n')) text += eol;
    if (!text.empty()) text += eol;
    text += "[" + std::string(section) + "]" + eol + line + eol;
}
}  // namespace AnimationInjector::IniText

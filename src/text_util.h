#pragma once

// Small text helpers that more than one file needs. ASCII only: the other bytes (UTF-8) stay as they are, whatever the
// system's locale.

#include <filesystem>
#include <string>
#include <string_view>

namespace stardraft::text {

// A to Z in lower case.
inline std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

// Without the white space at both ends (space, tab, line ends, \v and \f).
inline std::string trim(std::string_view s) {
    constexpr std::string_view kSpace = " \t\r\n\v\f";
    const size_t a = s.find_first_not_of(kSpace);
    return a == std::string_view::npos ? std::string() : std::string(s.substr(a, s.find_last_not_of(kSpace) - a + 1));
}

// Each `from` becomes `to` (an empty `from`: the text as it is).
inline std::string replaceAll(std::string s, std::string_view from, std::string_view to) {
    if (from.empty()) return s;
    for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
    return s;
}

// A path as UTF-8 text, and back (path::string() can throw on Windows for a letter outside the system's code page).
inline std::string ofPath(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}
inline std::filesystem::path toPath(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

}  // namespace stardraft::text

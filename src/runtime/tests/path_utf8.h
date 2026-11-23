// path_utf8.h: a std::filesystem::path and the UTF-8 bytes of a std::string, for the host tests that keep paths as UTF-8
// text. Since C++20 path::u8string() returns a std::u8string and std::filesystem::u8path is deprecated, so a test that
// hands a UTF-8 std::string to the sender, or reads one back, converts through these two functions.
#pragma once

#include <filesystem>
#include <string>

namespace nevr_test {

/// The UTF-8 bytes of `path` as a std::string.
inline std::string Utf8(const std::filesystem::path& path) {
  const std::u8string text = path.u8string();
  return std::string(text.begin(), text.end());
}

/// The path whose UTF-8 spelling is `utf8`.
inline std::filesystem::path PathFromUtf8(const std::string& utf8) {
  return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

}  // namespace nevr_test

#pragma once

// The literal the sentinel carries (ADR 0049, rule D7): NEVR-RUNTIME-LIBRARY <name> as one NUL-bounded string. It is built at compile
// time from the baseline's file name (runtime_load.h, kBaselineFileName), so the name has one home. The load check reads it from the
// sentinel's bytes (tools/internal/loadcheck, CheckRuntime).

#include <array>
#include <cstddef>

#include "quest/shim/runtime_load.h"

namespace nevr_quest::runtime_load {

namespace literal_detail {

constexpr char kKeyword[] = "NEVR-RUNTIME-LIBRARY ";
constexpr std::size_t kKeywordBytes = sizeof kKeyword - 1;

constexpr std::size_t TextLength(const char* text) noexcept {
  std::size_t n = 0;
  while (text[n] != '\0') ++n;
  return n;
}

constexpr std::size_t kNameBytes = TextLength(kBaselineFileName);

// NUL, the keyword, the name, NUL.
constexpr std::size_t kLiteralBytes = 1 + kKeywordBytes + kNameBytes + 1;

constexpr std::array<char, kLiteralBytes> Build() noexcept {
  std::array<char, kLiteralBytes> out{};
  std::size_t at = 0;
  out[at++] = '\0';
  for (std::size_t i = 0; i < kKeywordBytes; ++i) out[at++] = kKeyword[i];
  for (std::size_t i = 0; i < kNameBytes; ++i) out[at++] = kBaselineFileName[i];
  out[at++] = '\0';
  return out;
}

}  // namespace literal_detail

inline constexpr auto kRuntimeLiteral = literal_detail::Build();

}  // namespace nevr_quest::runtime_load

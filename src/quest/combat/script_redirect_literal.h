// The literal the registering image carries: NEVR-SCRIPT-REDIRECT <tail> <hash16>,... as one NUL-bounded string (ADR 0049, rule
// D3). It is built at compile time from the list the combat area registers (script_redirect_list.h) and the tail the redirect
// names end in (quest/plugin/script_redirect.h), so the list has one home. The load check reads the literal from the bytes of the
// registering library (tools/internal/loadcheck, CheckRedirect).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "quest/combat/script_redirect_list.h"
#include "quest/plugin/script_redirect.h"

namespace nevr_quest::combat::script_redirect {

namespace literal_detail {

constexpr char kKeyword[] = "NEVR-SCRIPT-REDIRECT ";
constexpr std::size_t kKeywordBytes = sizeof kKeyword - 1;
constexpr std::size_t kHashTextDigits = 16;
constexpr std::size_t kHashBits = 64;        // a stock hash is 64 bits: sixteen hex digits
constexpr std::size_t kBitsPerHexDigit = 4;
constexpr std::uint64_t kHexDigitMask = 0xF;
static_assert(kHashTextDigits * kBitsPerHexDigit == kHashBits, "each hex digit is four bits of the hash");

constexpr std::size_t TextLength(const char* text) noexcept {
  std::size_t n = 0;
  while (text[n] != '\0') ++n;
  return n;
}

// NUL, the keyword, the tail, a space, the hashes separated by commas, NUL.
constexpr std::size_t kLiteralBytes = 1 + kKeywordBytes + TextLength(::nevr_quest::script_redirect::kRedirectTail) + 1 +
                                      kCount * kHashTextDigits + (kCount - 1) + 1;

constexpr std::array<char, kLiteralBytes> Build() noexcept {
  constexpr char kHex[] = "0123456789abcdef";
  std::array<char, kLiteralBytes> out{};
  std::size_t at = 0;
  out[at++] = '\0';
  for (std::size_t i = 0; i < kKeywordBytes; ++i) out[at++] = kKeyword[i];
  const char* const tail = ::nevr_quest::script_redirect::kRedirectTail;
  for (std::size_t i = 0; tail[i] != '\0'; ++i) out[at++] = tail[i];
  out[at++] = ' ';
  for (std::uint32_t k = 0; k < kCount; ++k) {
    if (k != 0) out[at++] = ',';
    for (std::size_t d = 0; d < kHashTextDigits; ++d) {
      out[at++] = kHex[(kHashes[k] >> (kHashBits - kBitsPerHexDigit * (d + 1))) & kHexDigitMask];
    }
  }
  out[at++] = '\0';
  return out;
}

}  // namespace literal_detail

inline constexpr auto kLiteral = literal_detail::Build();

}  // namespace nevr_quest::combat::script_redirect

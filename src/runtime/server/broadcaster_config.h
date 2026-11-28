#pragma once

#include <cstdint>

// The broadcaster's netconfig mask (CBroadcaster::Initialize, 0x140F7FE50, fourth parameter). Bit 0 is allow_incoming:
// a dedicated lobby accepts incoming connections only when it is set. Bits 1-11 come from the netconfig JSON and are
// never touched here.
namespace nevr_broadcaster_config {

inline constexpr std::uint32_t kAllowIncomingBit = 0x1u;

/// Sets allow_incoming in a netconfig mask. Returns true when the bit was clear and is now set, false when it was
/// already set or when there is no mask (a null mask is left alone).
inline bool ForceAllowIncoming(std::uint32_t* mask) {
  if (mask == nullptr || (*mask & kAllowIncomingBit) != 0) return false;
  *mask |= kAllowIncomingBit;
  return true;
}

// The dedicated server's broadcaster port. -server-port (g_serverPortArg) wins over network.server_port (g_serverPortCfg),
// and with neither set the game's own port binds: the port CBroadcaster::Initialize was called with, from the netconfig JSON
// (6792 in the shipped netconfig_dedicatedserver.json).

/// The highest port number (the game's port field is 16 bits).
inline constexpr std::uint16_t kMaxServerPort = 65535;
/// A port in decimal: the digits are read as base 10.
inline constexpr std::uint32_t kDecimalBase = 10;
inline constexpr char kDigitZero = '0';
inline constexpr char kDigitNine = '9';

/// Reads a port: decimal digits, 1 to 65535. Null or empty is "not set": 0 and not invalid. Anything else is 0 and invalid.
inline std::uint16_t ParseServerPort(const char* text, bool* invalid) {
  if (invalid != nullptr) *invalid = false;
  if (text == nullptr || text[0] == '\0') return 0;
  std::uint32_t value = 0;
  for (const char* p = text; *p != '\0'; ++p) {
    if (*p < kDigitZero || *p > kDigitNine) {
      if (invalid != nullptr) *invalid = true;
      return 0;
    }
    value = value * kDecimalBase + static_cast<std::uint32_t>(*p - kDigitZero);
    if (value > kMaxServerPort) {
      if (invalid != nullptr) *invalid = true;
      return 0;
    }
  }
  if (value == 0) {
    if (invalid != nullptr) *invalid = true;
    return 0;
  }
  return static_cast<std::uint16_t>(value);
}

/// The port a dedicated server asks for: the argument when given, else the config line, else 0 (the game's own port).
inline std::uint16_t ResolveServerPort(std::uint16_t argPort, std::uint16_t configPort) {
  return argPort != 0 ? argPort : configPort;
}

/// Where the port came from, for the log line: "arg", "config" or "stock" (neither is set).
inline const char* ServerPortSource(std::uint16_t argPort, std::uint16_t configPort) {
  if (argPort != 0) return "arg";
  if (configPort != 0) return "config";
  return "stock";
}

/// The port the game's CBroadcaster::Initialize binds: the server port when one is set, else the game's own (stockPort).
/// The game's port field is 16 bits wide, so a server port above 32767 is passed as its bit pattern.
inline std::int16_t BindPortFor(std::int16_t stockPort, std::uint16_t serverPort) {
  return serverPort != 0 ? static_cast<std::int16_t>(serverPort) : stockPort;
}

}  // namespace nevr_broadcaster_config

#pragma once

// The release channel a player names (docs/adr/0024-pc-self-update.md, section 2; docs/adr/0012-static-install-root.md),
// as text: the launch option `-set-nevr-release-channel <channel>` read from the game's command line, and `update.channel`
// read from and written into the nEVR root's config.yaml. Pure: no I/O, no platform header, so a test drives every branch
// (src/runtime/tests/channel_config_test.cpp). The host acts on it (core/update/fetch_start.h); the runtime's own reader of
// config.yaml is yaml-cpp (core/nevr_config.cpp), which the host does not link.
//
// The config reader and the edit understand the block form the shipped examples use:
//
//   update:
//     channel: beta   # a comment
//
// An `update:` entry at the top level (no indentation), whose keys are indented by one common amount, with `channel` a plain
// scalar, optionally in single or double quotes. Any other shape of the `update` entry or of its `channel` value (a flow
// mapping `update: {channel: beta}`, a sequence, a block scalar, an anchor, an alias, a tag, a tab in the indentation, an
// escape inside quotes) is kUnsupported: the reader reports it and the edit changes nothing. A config.yaml that holds
// another document shape is never rewritten by the host.

#include <cstdint>
#include <string>
#include <string_view>

namespace nevr_update {

/// The launch option's token, exactly as the game's command line carries it.
inline constexpr char kChannelOptionToken[] = "-set-nevr-release-channel";
/// The channels the option and update.channel accept (policy.h kStableChannel, kBetaChannel), as the log names them.
inline constexpr char kAcceptedChannels[] = "stable,beta";
/// The indentation an `update` block gets when the host writes its first key.
inline constexpr char kDefaultChildIndent[] = "  ";

enum class OptionState : std::uint8_t {
  kAbsent,        ///< no option token on the command line
  kMissingValue,  ///< the token is the last one, or the next token is another option
  kGiven,         ///< `value` is the next token's text
};

struct ChannelOptionArg {
  OptionState state = OptionState::kAbsent;
  std::string value;
};

/// The option as the game's own parser reads the line (runtime/lifecycle/cmdline_strip.h, nevr_cmdline::Tokenize): an option
/// token whose text is exactly kChannelOptionToken, then the token after it when that token is not an option. A quoted
/// `"-set-nevr-release-channel"` is a parameter to the game, not an option, so it is not taken; nor is the token when it is
/// the value of another option. A value in quotes is taken without them. When the option is given more than once, the last
/// one counts.
ChannelOptionArg ParseChannelOption(std::string_view command_line);

enum class ConfigShape : std::uint8_t {
  kNoChannel,    ///< no `update` entry, or one with no `channel` key: nothing is named
  kChannel,      ///< `value` is update.channel (possibly empty)
  kUnsupported,  ///< the `update` entry or its `channel` value is not the block form above
};

struct ConfigChannel {
  ConfigShape shape = ConfigShape::kNoChannel;
  std::string value;
};

/// update.channel of the config.yaml text `text`.
ConfigChannel ReadConfigChannel(std::string_view text);

struct ChannelEdit {
  bool ok = false;       ///< false: the shape is kUnsupported and `text` is the input, unchanged
  bool changed = false;  ///< the text differs from the input
  std::string text;
};

/// `text` with update.channel set to `channel` (a known channel's name: no quoting is needed). Only the bytes of the channel's
/// value change when the key is there; the key is inserted right after the `update:` line when the block has no `channel`
/// (with the block's own indentation, kDefaultChildIndent when it has no key); an `update` block with the key is appended at
/// the end when there is none. Every other byte, comments and line endings included, is kept; a line the host adds ends the way
/// the file's first line does ("\r\n" or "\n").
ChannelEdit SetConfigChannel(std::string_view text, std::string_view channel);

}  // namespace nevr_update

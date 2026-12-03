#include "core/update/channel_config.h"

#include "runtime/lifecycle/cmdline_strip.h"

#include <cstddef>
#include <vector>

namespace nevr_update {
namespace {

constexpr char kUpdateKey[] = "update";
constexpr char kChannelKey[] = "channel";
constexpr char kUtf8Bom[] = "\xEF\xBB\xBF";
constexpr std::size_t kUtf8BomBytes = sizeof(kUtf8Bom) - 1;

// One line of the text: [begin, end) without its line ending, and the end of the line ending (`next`).
struct Line {
  std::size_t begin = 0;
  std::size_t end = 0;
  std::size_t next = 0;
};

std::vector<Line> LinesOf(std::string_view text) {
  std::vector<Line> lines;
  std::size_t at = text.substr(0, kUtf8BomBytes) == kUtf8Bom ? kUtf8BomBytes : 0;
  while (at < text.size()) {
    Line line;
    line.begin = at;
    std::size_t newline = text.find('\n', at);
    if (newline == std::string_view::npos) newline = text.size();
    line.end = newline;
    if (line.end > line.begin && text[line.end - 1] == '\r') --line.end;
    line.next = newline < text.size() ? newline + 1 : newline;
    lines.push_back(line);
    at = line.next;
  }
  return lines;
}

// The line ending the file's first line uses; "\n" when it has none.
std::string_view LineEndingOf(std::string_view text) {
  const std::size_t newline = text.find('\n');
  if (newline != std::string_view::npos && newline > 0 && text[newline - 1] == '\r') return "\r\n";
  return "\n";
}

bool IsBlankOrComment(std::string_view content) {
  for (const char c : content) {
    if (c == ' ') continue;
    return c == '#';
  }
  return true;
}

// The leading spaces of a line. A tab before the first other character is `tab`.
std::size_t IndentOf(std::string_view content, bool* tab) {
  std::size_t i = 0;
  while (i < content.size() && (content[i] == ' ' || content[i] == '\t')) {
    if (content[i] == '\t') *tab = true;
    ++i;
  }
  return i;
}

// `content` (after its indentation) is `<key>` then optional spaces then ':' then a space, a comment or the end. `after` is the
// offset just past the ':'.
bool KeyIs(std::string_view content, std::string_view key, std::size_t* after) {
  if (content.substr(0, key.size()) != key) return false;
  std::size_t i = key.size();
  while (i < content.size() && content[i] == ' ') ++i;
  if (i >= content.size() || content[i] != ':') return false;
  ++i;
  if (i < content.size() && content[i] != ' ' && content[i] != '#') return false;
  *after = i;
  return true;
}

// The `channel` value of the line's text after its ':' (`rest`): where the value starts and ends in `rest`, and its text.
struct ValueSpan {
  bool ok = false;
  std::size_t begin = 0;  ///< first byte of the value (its opening quote included)
  std::size_t end = 0;    ///< one past its last byte (its closing quote included)
  std::string value;
};

ValueSpan ValueOf(std::string_view rest) {
  ValueSpan span;
  std::size_t i = 0;
  while (i < rest.size() && rest[i] == ' ') ++i;
  span.begin = i;
  if (i >= rest.size() || rest[i] == '#') {
    span.end = i;
    span.ok = true;
    return span;
  }
  const char first = rest[i];
  if (first == '"' || first == '\'') {
    const std::size_t close = rest.find(first, i + 1);
    if (close == std::string_view::npos) return span;
    const std::string_view inner = rest.substr(i + 1, close - i - 1);
    // An escape (double quotes) or a doubled quote (single quotes) is not read here.
    if (first == '"' && inner.find('\\') != std::string_view::npos) return span;
    if (first == '\'' && close + 1 < rest.size() && rest[close + 1] == '\'') return span;
    std::size_t tail = close + 1;
    while (tail < rest.size() && rest[tail] == ' ') ++tail;
    if (tail < rest.size() && rest[tail] != '#') return span;
    span.end = close + 1;
    span.value = std::string(inner);
    span.ok = true;
    return span;
  }
  // A plain scalar. These first characters start something else: a block scalar, an anchor, an alias, a tag, a flow collection,
  // a sequence entry, a directive.
  constexpr std::string_view kNotPlain = "|>&*![]{}-%@`,?";
  if (kNotPlain.find(first) != std::string_view::npos) return span;
  std::size_t end = i;
  while (end < rest.size() && !(rest[end] == '#' && rest[end - 1] == ' ')) ++end;
  while (end > i && rest[end - 1] == ' ') --end;
  span.end = end;
  span.value = std::string(rest.substr(i, end - i));
  if (span.value.find(": ") != std::string::npos) return span;  // a mapping on one line
  span.ok = true;
  return span;
}

// What the text holds for update.channel, with the offsets an edit needs.
struct Located {
  ConfigShape shape = ConfigShape::kNoChannel;
  bool has_update = false;
  std::size_t update_next = 0;    ///< the offset after the `update:` line's ending
  bool update_line_ended = true;  ///< the `update:` line has a line ending
  std::string child_indent;       ///< the indentation of the block's keys; empty when it has none
  bool has_channel = false;
  std::size_t value_begin = 0;    ///< absolute offsets of the channel's value
  std::size_t value_end = 0;
  bool value_empty = false;
  std::string value;
};

Located Locate(std::string_view text) {
  Located found;
  const std::vector<Line> lines = LinesOf(text);
  std::size_t i = 0;
  // The top-level `update:` entry.
  for (; i < lines.size(); ++i) {
    const std::string_view content = text.substr(lines[i].begin, lines[i].end - lines[i].begin);
    if (IsBlankOrComment(content)) continue;
    bool tab = false;
    if (IndentOf(content, &tab) != 0) continue;
    std::size_t after = 0;
    if (!KeyIs(content, kUpdateKey, &after)) continue;
    if (!IsBlankOrComment(content.substr(after))) {
      found.shape = ConfigShape::kUnsupported;  // `update: {...}` or a scalar: not the block form
      return found;
    }
    found.has_update = true;
    found.update_next = lines[i].next;
    found.update_line_ended = lines[i].next != lines[i].end;
    break;
  }
  if (!found.has_update) return found;
  // Its keys: the lines after it up to the next line at the top level.
  for (++i; i < lines.size(); ++i) {
    const std::string_view content = text.substr(lines[i].begin, lines[i].end - lines[i].begin);
    if (IsBlankOrComment(content)) continue;
    bool tab = false;
    const std::size_t indent = IndentOf(content, &tab);
    if (tab) {
      found.shape = ConfigShape::kUnsupported;
      return found;
    }
    if (indent == 0) break;  // the next top-level entry
    if (found.child_indent.empty()) found.child_indent = std::string(content.substr(0, indent));
    if (indent != found.child_indent.size()) continue;  // deeper: a key of a key
    const std::string_view key_line = content.substr(indent);
    if (key_line.front() == '-') {
      found.shape = ConfigShape::kUnsupported;  // a sequence
      return found;
    }
    std::size_t after = 0;
    if (!KeyIs(key_line, kChannelKey, &after)) continue;
    const ValueSpan span = ValueOf(key_line.substr(after));
    if (!span.ok) {
      found.shape = ConfigShape::kUnsupported;
      return found;
    }
    const std::size_t rest_at = lines[i].begin + indent + after;
    found.has_channel = true;
    found.value_begin = rest_at + span.begin;
    found.value_end = rest_at + span.end;
    found.value_empty = span.begin == span.end;
    found.value = span.value;
    found.shape = ConfigShape::kChannel;
    return found;
  }
  return found;
}

}  // namespace

ChannelOptionArg ParseChannelOption(std::string_view command_line) {
  ChannelOptionArg arg;
  const std::vector<nevr_cmdline::Token> tokens = nevr_cmdline::Tokenize(command_line);
  for (std::size_t i = 0; i < tokens.size(); ++i) {
    if (!tokens[i].option || tokens[i].text != kChannelOptionToken) continue;
    if (i + 1 < tokens.size() && !tokens[i + 1].option) {
      arg.state = OptionState::kGiven;
      arg.value = std::string(tokens[i + 1].text);
      ++i;
    } else {
      arg.state = OptionState::kMissingValue;
      arg.value.clear();
    }
  }
  return arg;
}

ConfigChannel ReadConfigChannel(std::string_view text) {
  const Located found = Locate(text);
  ConfigChannel out;
  out.shape = found.shape;
  if (found.shape == ConfigShape::kChannel) out.value = found.value;
  return out;
}

ChannelEdit SetConfigChannel(std::string_view text, std::string_view channel) {
  ChannelEdit edit;
  edit.text = std::string(text);
  const Located found = Locate(text);
  if (found.shape == ConfigShape::kUnsupported) return edit;
  edit.ok = true;
  const std::string_view eol = LineEndingOf(text);
  if (found.has_channel) {
    if (found.value == channel && !found.value_empty) return edit;
    std::string value(channel);
    // An empty value followed by a comment keeps one space between the value and the comment.
    if (found.value_empty && found.value_end < text.size() && text[found.value_end] == '#') value += ' ';
    // `channel:` with nothing after the colon gets the space a value needs.
    if (found.value_empty && found.value_begin > 0 && text[found.value_begin - 1] == ':') value.insert(0, " ");
    edit.text = std::string(text.substr(0, found.value_begin)) + value + std::string(text.substr(found.value_end));
  } else if (found.has_update) {
    const std::string indent = found.child_indent.empty() ? std::string(kDefaultChildIndent) : found.child_indent;
    std::string line = indent + std::string(kChannelKey) + ": " + std::string(channel);
    std::string inserted = found.update_line_ended ? line + std::string(eol) : std::string(eol) + line;
    edit.text = std::string(text.substr(0, found.update_next)) + inserted + std::string(text.substr(found.update_next));
  } else {
    std::string tail;
    if (!text.empty() && text.back() != '\n') tail += std::string(eol);
    tail += std::string(kUpdateKey) + ":" + std::string(eol) + kDefaultChildIndent + kChannelKey + ": " + std::string(channel) +
            std::string(eol);
    edit.text = std::string(text) + tail;
  }
  edit.changed = edit.text != text;
  return edit;
}

}  // namespace nevr_update

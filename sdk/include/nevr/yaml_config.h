/* yaml_config.h — Minimal YAML config parser for nevr-runtime plugins.
 *
 * Handles the subset of YAML we actually use in plugin configs:
 *   - Scalars: key: value (string, int, float, bool)
 *   - Comments: # full-line and inline
 *   - Lists: key:\n  - item\n  - item; the items may also sit at the key's own indent: key:\n- item\n- item
 *   - Flow lists on the key's line: key: [a, "b, c", 'd']; [] is an empty list
 *   - Simple objects in lists: key:\n  - {prefix: "x", max_length: 80}
 *
 * Does NOT handle: anchors, aliases, multi-line strings, nested flow
 * sequences, nested mappings, tags, or anything else from the full YAML spec.
 * A value this reader cannot read as a flow list is kept as scalar text.
 */
#pragma once

#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

/* The base of a decimal integer token: the subset's only number base. */
inline constexpr int kYamlDecimalBase = 10;

/* Reads the integer a scalar starts with: leading whitespace, an optional '+' (not before a sign), then decimal digits.
 * Text after the digits is not read, so `80px` is 80, as the subset always read it. The value is held in 64 bits: text
 * past that range, and text with no digit, read no integer. Returns false, and the caller keeps its fallback, then. */
inline bool yaml_parse_decimal(const std::string& text, long long& value) {
    const size_t first = text.find_first_not_of(" \t\n\v\f\r");
    if (first == std::string::npos) return false;
    size_t begin = first;
    if (text[begin] == '+') {
        begin++;
        if (begin == text.size() || text[begin] < '0' || text[begin] > '9') return false;
    }
    const char* const from = text.data() + begin;
    const char* const last = text.data() + text.size();
    const std::from_chars_result result = std::from_chars(from, last, value, kYamlDecimalBase);
    return result.ec == std::errc{};
}

struct YamlValue {
    std::string str;
    std::vector<std::string> list;
    /* For list-of-objects: each object is a flat map of key→value */
    std::vector<std::unordered_map<std::string, std::string>> object_list;

    bool is_list = false;
    bool is_object_list = false;

    bool as_bool(bool fallback = false) const {
        if (str == "true" || str == "yes" || str == "on") return true;
        if (str == "false" || str == "no" || str == "off") return false;
        return fallback;
    }
    /* A value past int's range is refused, and the fallback is kept: it is never wrapped into the range. */
    int as_int(int fallback = 0) const {
        long long v = 0;
        if (!yaml_parse_decimal(str, v)) return fallback;
        if (v < std::numeric_limits<int>::min() || v > std::numeric_limits<int>::max()) return fallback;
        return static_cast<int>(v);
    }
    /* A negative value, or one past uint32_t's range, is refused and the fallback kept; it is never wrapped. */
    uint32_t as_uint32(uint32_t fallback = 0) const {
        long long v = 0;
        if (!yaml_parse_decimal(str, v)) return fallback;
        if (v < 0 || v > std::numeric_limits<uint32_t>::max()) return fallback;
        return static_cast<uint32_t>(v);
    }
};

using YamlConfig = std::unordered_map<std::string, YamlValue>;

inline std::string yaml_trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

inline std::string yaml_unquote(const std::string& s) {
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') ||
                           (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

inline std::string yaml_strip_comment(const std::string& s) {
    bool in_quote = false;
    char quote_char = 0;
    for (size_t i = 0; i < s.size(); i++) {
        if (!in_quote && (s[i] == '"' || s[i] == '\'')) {
            in_quote = true;
            quote_char = s[i];
        } else if (in_quote && s[i] == quote_char) {
            in_quote = false;
        } else if (!in_quote && s[i] == '#') {
            return s.substr(0, i);
        }
    }
    return s;
}

inline int yaml_indent(const std::string& line) {
    int n = 0;
    for (char c : line) {
        if (c == ' ') n++;
        else break;
    }
    return n;
}

/* True when a trimmed line is a block sequence item: a dash followed by a space or a tab and text. `-x` is text, not an
 * item, and a bare `-` has no text. Used for the items at the key's own indent, where a line that is not an item is a key. */
inline bool yaml_is_block_item(const std::string& trimmed) {
    return trimmed.size() > 1 && trimmed[0] == '-' && (trimmed[1] == ' ' || trimmed[1] == '\t');
}

/* Parse a simple inline {key: val, key: val} object */
inline std::unordered_map<std::string, std::string> yaml_parse_inline_object(const std::string& s) {
    std::unordered_map<std::string, std::string> obj;
    /* Strip braces */
    auto start = s.find('{');
    auto end = s.rfind('}');
    if (start == std::string::npos || end == std::string::npos) return obj;
    std::string inner = s.substr(start + 1, end - start - 1);

    /* Split on commas (not inside quotes) */
    std::vector<std::string> pairs;
    std::string current;
    bool in_q = false;
    for (char c : inner) {
        if (c == '"' || c == '\'') in_q = !in_q;
        if (c == ',' && !in_q) {
            pairs.push_back(current);
            current.clear();
        } else {
            current += c;
        }
    }
    if (!current.empty()) pairs.push_back(current);

    for (auto& p : pairs) {
        auto colon = p.find(':');
        if (colon == std::string::npos) continue;
        std::string k = yaml_trim(p.substr(0, colon));
        std::string v = yaml_trim(p.substr(colon + 1));
        obj[yaml_unquote(k)] = yaml_unquote(v);
    }
    return obj;
}

/* The brackets of a flow sequence: its first and its last character. */
inline constexpr size_t kYamlFlowBrackets = 2;

/* Parse a flow sequence, the whole value `[a, "b, c", 'd']`, into items. Returns false, and adds no item, when the text is
 * not one: it does not start with '[' and end with ']'; a bracket sits outside the quotes inside it (a nested sequence is
 * outside the subset); or a quote opened at an item's start never closes. `[]` and a trailing comma give no empty item. A
 * quote opens only at an item's start, so an apostrophe inside plain text (`[it's, b]`) is part of the text. */
inline bool yaml_parse_flow_sequence(const std::string& s, std::vector<std::string>& items) {
    if (s.size() < kYamlFlowBrackets || s.front() != '[' || s.back() != ']') return false;
    const std::string inner = s.substr(1, s.size() - kYamlFlowBrackets);
    std::vector<std::string> parsed;
    std::string current;
    bool in_quote = false;
    char quote_char = 0;
    for (char c : inner) {
        if (in_quote) {
            if (c == quote_char) in_quote = false;
            current += c;
        } else if ((c == '"' || c == '\'') && yaml_trim(current).empty()) {
            in_quote = true;
            quote_char = c;
            current += c;
        } else if (c == '[' || c == ']') {
            return false;
        } else if (c == ',') {
            parsed.push_back(current);
            current.clear();
        } else {
            current += c;
        }
    }
    if (in_quote) return false;
    parsed.push_back(current);
    for (const std::string& raw : parsed) {
        const std::string item = yaml_trim(raw);
        if (!item.empty()) items.push_back(yaml_unquote(item));
    }
    return true;
}

inline YamlConfig ParseYamlConfig(const std::string& text) {
    YamlConfig cfg;

    std::vector<std::string> lines;
    size_t pos = 0;
    while (pos < text.size()) {
        auto nl = text.find('\n', pos);
        if (nl == std::string::npos) {
            lines.push_back(text.substr(pos));
            break;
        }
        lines.push_back(text.substr(pos, nl - pos));
        pos = nl + 1;
    }

    std::string current_key;

    for (size_t i = 0; i < lines.size(); i++) {
        std::string raw = yaml_strip_comment(lines[i]);
        std::string trimmed = yaml_trim(raw);
        if (trimmed.empty()) continue;

        int indent = yaml_indent(raw);

        /* A block sequence may sit at its key's own indent (`key:\n- a`): an item at indent 0 after a key that opened a list
         * (current_key is cleared by a scalar or a flow list, so an item after one is not a list) belongs to that key. The dash is
         * the line's first character: a tab before it is not indentation this reader counts, and the line stays unread. */
        const bool item_at_key_indent =
            indent == 0 && !current_key.empty() && raw.front() == '-' && yaml_is_block_item(trimmed);

        /* Top-level key: value */
        if (indent == 0 && !item_at_key_indent) {
            auto colon = trimmed.find(':');
            if (colon == std::string::npos) continue;
            std::string key = yaml_trim(trimmed.substr(0, colon));
            std::string val = yaml_trim(trimmed.substr(colon + 1));

            current_key = key;

            if (val.empty()) {
                /* Block list or mapping follows — will be filled by subsequent lines */
                cfg[key] = YamlValue{};
            } else {
                YamlValue v;
                if (yaml_parse_flow_sequence(val, v.list)) {
                    v.is_list = true;
                } else {
                    v.str = yaml_unquote(val);
                }
                cfg[key] = v;
                current_key.clear();
            }
        }
        /* List item under current_key, indented or at the key's own indent */
        else if (!current_key.empty() && trimmed.size() > 1 && trimmed[0] == '-') {
            std::string item = yaml_trim(trimmed.substr(1));

            /* Check if it's an inline object: - {prefix: "...", max_length: 80} */
            if (!item.empty() && item.front() == '{') {
                auto obj = yaml_parse_inline_object(item);
                if (!obj.empty()) {
                    cfg[current_key].is_object_list = true;
                    cfg[current_key].is_list = true;
                    cfg[current_key].object_list.push_back(obj);
                }
            } else {
                cfg[current_key].is_list = true;
                cfg[current_key].list.push_back(yaml_unquote(item));
            }
        }
    }

    return cfg;
}

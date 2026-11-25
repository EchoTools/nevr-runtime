// The built-in log filter's configuration parsers and defaults (#2634). The types and declarations are in
// log_filter_config.h; this file holds the bodies, moved unchanged from builtin_filter.cpp, which keeps the file search.

#include "runtime/log/log_filter_config.h"

#include <charconv>
#include <cstdlib>
#include <exception>
#include <string>
#include <system_error>
#include <vector>

#include <nlohmann/json.hpp>

#include "nevr/yaml_config.h"

namespace nevr_log_filter_config {

static std::string StripComments(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    bool in_string = false;
    size_t i = 0;
    while (i < input.size()) {
        if (input[i] == '"' && (i == 0 || input[i - 1] != '\\')) {
            in_string = !in_string;
            out += input[i++];
        } else if (!in_string && i + 1 < input.size() && input[i] == '/' && input[i + 1] == '/') {
            while (i < input.size() && input[i] != '\n') ++i;
        } else if (!in_string && i + 1 < input.size() && input[i] == '/' && input[i + 1] == '*') {
            i += 2;
            while (i + 1 < input.size() && !(input[i] == '*' && input[i + 1] == '/')) ++i;
            if (i + 1 < input.size()) i += 2;
        } else {
            out += input[i++];
        }
    }
    return out;
}

LogFilterConfig ParseJsonConfig(const std::string& json_str) {
    std::string clean = StripComments(json_str);
    // #2634: start from the built-in defaults, so a key the file does not name keeps its default.
    LogFilterConfig cfg = MakeDefaultConfig();

    try {
        auto j = nlohmann::json::parse(clean);

        cfg.min_level = j.value("min_level", cfg.min_level);
        cfg.max_line_length = j.value("max_line_length", cfg.max_line_length);
        cfg.timestamps = j.value("timestamps", cfg.timestamps);
        cfg.passthrough_to_engine = j.value("passthrough_to_engine", cfg.passthrough_to_engine);

        cfg.console_enabled = j.value("console_enabled", cfg.console_enabled);
        cfg.console_color = j.value("console_color", cfg.console_color);

        cfg.file_enabled = j.value("file_enabled", cfg.file_enabled);
        cfg.file_dir = j.value("file_dir", cfg.file_dir);
        cfg.file_jsonl = j.value("file_jsonl", cfg.file_jsonl);

        cfg.rotate_enabled = j.value("rotate_enabled", cfg.rotate_enabled);
        cfg.rotate_max_size_mb = j.value("rotate_max_size_mb", cfg.rotate_max_size_mb);
        cfg.rotate_interval_min = j.value("rotate_interval_min", cfg.rotate_interval_min);
        cfg.client_log_cap_mb = j.value("client_log_cap_mb", cfg.client_log_cap_mb);
        cfg.server_log_cap_mb = j.value("server_log_cap_mb", cfg.server_log_cap_mb);

        // #2634: a named list replaces the default list; it does not add to it.
        if (j.contains("suppress_channels")) {
            cfg.suppress_channels.clear();
            for (const auto& s : j["suppress_channels"])
                cfg.suppress_channels.push_back(s.get<std::string>());
        }
        if (j.contains("suppress_patterns")) {
            cfg.suppress_patterns.clear();
            for (const auto& s : j["suppress_patterns"])
                cfg.suppress_patterns.push_back(s.get<std::string>());
        }

        if (j.contains("truncate_patterns")) {
            cfg.truncate_rules.clear();
            for (const auto& item : j["truncate_patterns"]) {
                TruncateRule rule;
                rule.prefix = item.value("prefix", "");
                rule.max_length = item.value("max_length", 0);
                if (!rule.prefix.empty() && rule.max_length > 0)
                    cfg.truncate_rules.push_back(rule);
            }
        }
    } catch (const std::exception&) {
        // #2634: the defaults start leaves valid true; a text that does not parse, or a value of the wrong type, is not a
        // valid config. The block throws nlohmann::json::exception (parse_error, type_error) and, from its string and
        // vector growth, std::bad_alloc; nlohmann's exceptions derive from std::exception, so this names both.
        cfg.valid = false;
        return cfg;
    }

    if (cfg.max_line_length < 0) cfg.max_line_length = 0;
    cfg.valid = true;
    return cfg;
}

// The base of the decimal integers the YAML reader parses (sdk/include/nevr/yaml_config.h as_int).
static constexpr int kDecimalBase = 10;

// A value reads as a bool exactly when the SDK's as_bool does not fall back: the same six words.
static bool ReadableBool(const std::string& text) {
    return text == "true" || text == "yes" || text == "on" || text == "false" || text == "no" || text == "off";
}

// A value reads as an int, or as a uint32, exactly when the SDK's reader does not fall back. The SDK returns the fallback it
// is given only when it refuses the text, so two different fallbacks give one answer exactly when the text reads. This asks
// the SDK's own range checks, and keeps no second copy of them here (#2801).
static bool ReadableInt(const YamlValue& v) { return v.as_int(0) == v.as_int(1); }
static bool ReadableUint32(const YamlValue& v) { return v.as_uint32(0) == v.as_uint32(1); }

// A truncate max_length reads as a positive decimal integer: std::from_chars must take the whole text (no trailing text,
// no leading space) and the value must be above 0. `value` is written only when the text reads.
static bool ReadablePositiveInt(const std::string& text, int& value) {
    int parsed = 0;
    const char* const last = text.data() + text.size();
    const std::from_chars_result result = std::from_chars(text.data(), last, parsed, kDecimalBase);
    if (result.ec != std::errc{} || result.ptr != last || parsed <= 0) return false;
    value = parsed;
    return true;
}

LogFilterConfig ParseYamlLogFilterConfig(const std::string& yaml_str) {
    YamlConfig y = ParseYamlConfig(yaml_str);
    // #2634: start from the built-in defaults, so a key the file does not name keeps its default.
    LogFilterConfig cfg = MakeDefaultConfig();

    // #2634 follow-up: a named key whose value does not read keeps the field's current value, the built-in default the
    // parser started from, and its key is recorded in unreadable_keys. The fallback is never a literal.
    auto read_bool = [&](const char* key, bool& field) {
        if (!y.count(key)) return;
        const YamlValue& v = y.at(key);
        field = v.as_bool(field);
        if (!ReadableBool(v.str)) cfg.unreadable_keys.push_back(key);
    };
    auto read_int = [&](const char* key, int& field) {
        if (!y.count(key)) return;
        const YamlValue& v = y.at(key);
        field = v.as_int(field);
        if (!ReadableInt(v)) cfg.unreadable_keys.push_back(key);
    };
    auto read_uint32 = [&](const char* key, uint32_t& field) {
        if (!y.count(key)) return;
        const YamlValue& v = y.at(key);
        field = v.as_uint32(field);
        if (!ReadableUint32(v)) cfg.unreadable_keys.push_back(key);
    };

    read_uint32("min_level", cfg.min_level);
    read_int("max_line_length", cfg.max_line_length);
    read_bool("timestamps", cfg.timestamps);
    read_bool("passthrough_to_engine", cfg.passthrough_to_engine);

    read_bool("console_enabled", cfg.console_enabled);
    read_bool("console_color", cfg.console_color);

    read_bool("file_enabled", cfg.file_enabled);
    // #2634: a folder is text. A flow list leaves its text empty (yaml_config.h), and a key with no value is empty too:
    // neither has a folder to read, so it keeps the default and is named.
    if (y.count("file_dir")) {
        const YamlValue& v = y.at("file_dir");
        if (v.str.empty()) {
            cfg.unreadable_keys.push_back("file_dir");
        } else {
            cfg.file_dir = v.str;
        }
    }
    read_bool("file_jsonl", cfg.file_jsonl);

    read_bool("rotate_enabled", cfg.rotate_enabled);
    read_int("rotate_max_size_mb", cfg.rotate_max_size_mb);
    read_int("rotate_interval_min", cfg.rotate_interval_min);
    read_int("client_log_cap_mb", cfg.client_log_cap_mb);
    read_int("server_log_cap_mb", cfg.server_log_cap_mb);

    // #2634 follow-up: a list key is read as a list only. A flow sequence (`[a, b]`, `[]`) or a block list is one; text
    // that is not a list keeps the default and is named. An empty value is not an empty list: `[]` is the spelling for one.
    // Q4b: an object item is not a pattern. The reader keeps the objects apart from the text items, so each is left out and
    // named "<key>.object[<index>]" (the index among the object items), and the text items beside it are kept.
    auto read_list = [&](const char* key, std::vector<std::string>& field) {
        if (!y.count(key)) return;
        const YamlValue& v = y.at(key);
        if (!v.is_list) {
            cfg.unreadable_keys.push_back(key);
            return;
        }
        field = v.list;
        for (size_t index = 0; index < v.object_list.size(); ++index) {
            cfg.dropped_rules.push_back(std::string(key) + ".object[" + std::to_string(index) + "]");
        }
    };
    read_list("suppress_channels", cfg.suppress_channels);
    read_list("suppress_patterns", cfg.suppress_patterns);

    // #2634: a named list replaces the default rules. A value that is not a list keeps them and is named; a rule whose
    // max_length is not a positive integer is left out and named by its index among the rule objects (dropped_rules).
    if (y.count("truncate_patterns")) {
        if (y.at("truncate_patterns").is_list) {
            cfg.truncate_rules.clear();
        } else {
            cfg.unreadable_keys.push_back("truncate_patterns");
        }
    }
    // Q4b: a text item (`- oops`, or a piece of a flow list of objects) is not a rule. The reader keeps text items apart
    // from objects, so each is left out and named "truncate_patterns.text[<index>]" (the index among the text items).
    if (y.count("truncate_patterns") && y.at("truncate_patterns").is_list) {
        const size_t text_items = y.at("truncate_patterns").list.size();
        for (size_t index = 0; index < text_items; ++index) {
            cfg.dropped_rules.push_back("truncate_patterns.text[" + std::to_string(index) + "]");
        }
    }
    if (y.count("truncate_patterns") && y.at("truncate_patterns").is_object_list) {
        const auto& objects = y.at("truncate_patterns").object_list;
        for (size_t index = 0; index < objects.size(); ++index) {
            const auto& obj = objects[index];
            TruncateRule rule;
            if (obj.count("prefix")) rule.prefix = obj.at("prefix");
            int max_length = 0;
            const bool length_readable =
                obj.count("max_length") != 0 && ReadablePositiveInt(obj.at("max_length"), max_length);
            if (!length_readable) {
                cfg.dropped_rules.push_back("truncate_patterns[" + std::to_string(index) + "].max_length");
            }
            if (rule.prefix.empty()) {
                cfg.dropped_rules.push_back("truncate_patterns[" + std::to_string(index) + "].prefix");
            }
            if (!length_readable || rule.prefix.empty()) continue;
            rule.max_length = max_length;
            cfg.truncate_rules.push_back(rule);
        }
    }

    if (cfg.max_line_length < 0) cfg.max_line_length = 0;
    cfg.valid = true;
    return cfg;
}

bool IsListKey(const std::string& key) {
    return key == "suppress_channels" || key == "suppress_patterns" || key == "truncate_patterns";
}

static bool EndsWith(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string DroppedRuleMessage(const std::string& name) {
    if (EndsWith(name, ".max_length")) return "is missing or not a positive integer; that truncate rule is not applied";
    if (EndsWith(name, ".prefix")) return "has no prefix; that truncate rule is not applied";
    if (name.find(".text[") != std::string::npos) {
        return "is not a truncate rule (a rule is {prefix: ..., max_length: ...}); it is not applied";
    }
    if (name.find(".object[") != std::string::npos && name.rfind("suppress_", 0) == 0) {
        return "is not a pattern (a pattern is text); it is not applied";
    }
    return "is not an item this filter reads; it is not applied";
}

LogFilterConfig MakeDefaultConfig() {
    LogFilterConfig cfg;
    cfg.min_level = nevr_log_level::kInfo;
    cfg.timestamps = true;
    cfg.passthrough_to_engine = false;
    cfg.max_line_length = 500;

    cfg.console_enabled = true;
    cfg.console_color = true;

    cfg.file_enabled = true;
    cfg.file_jsonl = true;
    cfg.rotate_enabled = true;
    cfg.rotate_max_size_mb = 50;
    cfg.rotate_interval_min = 0;
    cfg.client_log_cap_mb = kDefaultClientLogCapMb;
    cfg.server_log_cap_mb = kDefaultServerLogCapMb;

    cfg.suppress_channels = {
        "[LOADING TIPS]",
        "[DIALOGUE]",
        "[DEBUGPRINT]",
    };

    cfg.suppress_patterns = {
        // -- original patterns --------------------------------------------------
        "Resetting player data",
        "List element 0x",
        "CGameStats::From (JSON): Stat",
        "parent set to Auto but parent in Maya",
        "No item assignment found",
        "removing feature 'rift'",
        "could not find CSubtitleCS",
        "Unable to resolve script actor",
        "Ran out of pooled objective markers",
        "SetMaxLoudnessEnabled",
        "Applying new graphics settings",
        "Entrant Data Changed",
        "LobbyOwnerDataChangedCB",
        "PlayEmoteCB for user",
        "ghosted False",
        "expecting peer connection",
        "VoIP Muted",
        "VoIP Deafened",
        "Is Placeholder",
        "Is Ghost",
        "Is Bot",
        "Is Spectator",
        "Peer : 184467",
        "Alignment : 65535",
        "Loadout Number",
        "In VR",
        "UserID Hex",
        "Countdown UI disabled",
        "PickRandomTip:",
        "No screen stats info for game mode",

        // -- N18 audit additions (docs/standards/logging.md Rule 4) ---------------------------
        //
        // DATA: sampled echovr-server-32-2026-06-28T21-47-43.698.jsonl
        //       (299,187 lines, ~50 MB rotated). 97.5% of sustained lines were
        //       "[NEVR.PATCH] ExitProcess(3) suppressed in server mode (call #N)".
        //       Game-native startup lines (graphics settings, engine init,
        //       battle-pass/store cosmetics, allocator stats) accounted for the
        //       remainder.

        // Not suppressed (N78): "realdiv(". A script writes "realdiv(%x) divide by zero" at up to about 120 lines a second
        // (STARBURST). A pattern here deleted every one, and the count with them; collapse_format_rules.h gives the format one
        // identity, so the limiter writes three lines a window and one counted line.

        // Not suppressed (N77/N78): "ExitProcess(".
        // It is the #1 noise source (97.5% of sustained volume in the 2026-06-28 sample) — but it is a
        // NEVR-emitted line, and matching it by substring would also delete
        // "[NEVR.PATCH] ExitProcess(%u) called" (crash_recovery.cpp, ExitProcessHook), the report
        // of a REAL, allowed process exit. A rule that cannot tell a suppressed exit
        // from a real one is not a noise rule. NEVR lines are now exempt from these
        // patterns (ShouldSuppress/N77) and the volume is handled by rate-limited
        // summarisation (RateLimiter/N78), which collapses the run into a counted line
        // instead of erasing the event.

        // Graphics settings block — irrelevant for headless server, repeated at
        // startup, no operational value in any mode.
        "Graphics quality:",
        "MSAA mode:",
        "TAA:",
        "Multi-Res:",
        "Adaptive Res:",
        "Resolution Scale:",
        "Fullscreen:",
        "[SETTINGS TRANSLATOR] processing setting",

        // Engine internal initialization chatter — bounded at startup but pure
        // noise with no diagnostic value for operators.
        "Loading global archives",
        "Loading game archives",
        "Loading archive 0x",
        // Not suppressed (N77): "Finished initializing engine".
        // This string is the witness that headless boot advanced past each render
        // gate (N7, N8, N10). It fires ONCE per boot, so suppressing it would save
        // nothing measurable and destroy the evidence the next headless regression
        // is diagnosed with.
        "Initializing enumerate thread",
        "Forking enumerate thread",

        // Oculus / RAD provider init detail — engine lifecycle that no operator
        // reads.
        "Creating OVR provider",
        "Creating RAD provider",
        "Using RAD provider for mic input",

        // Battle pass and store cosmetic state — 186650 days remaining means
        // "forever"; this is commerce config, not ops.
        "CR15NetBattlePass",
        "CR15NetStore",

        // Memory allocator stats per level load — verbose internal detail.
        "[LEVELLOAD] Allocator used:",

        // -- dbgcore.dll symbol handler failure (harmless under Wine) ------------
        // The game's symbol handler tries to load Windows debug-help DLLs
        // (dbgcore.dll, dbghelp.dll, symsrv.dll) at Error level. Under Wine,
        // dbgcore.dll is not available — the failure is cosmetic since the
        // symbol handler is a debug facility, not a functional requirement.
        // The same "Failed to initialize symbol handler" prefix fires for all
        // three DLLs; we suppress only dbgcore (the one Wine definitively lacks).
        "couldn't load dbgcore.dll",
    };

    cfg.truncate_rules = {
        {"[PROFILE] Getting", 80},
        {"[PROFILE] Updating", 80},
        {"[CONFIGS] ConfigSuccessCB", 80},
    };

    cfg.valid = true;
    return cfg;
}

}  // namespace nevr_log_filter_config

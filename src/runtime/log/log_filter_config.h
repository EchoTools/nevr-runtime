#pragma once

// The built-in log filter's configuration (#2634): the type the filter holds, its defaults, and the parsers that read a
// log_filter_config file. Pure: no Windows API and no game hook, so a test links it (builtin_filter.cpp keeps the file
// search and the load). A key the file names replaces its default; a key it does not name keeps the default. A named
// list replaces the default list, it does not add to it.

#include <cstdint>
#include <string>
#include <vector>

#include "core/log_level.h"

namespace nevr_log_filter_config {

struct TruncateRule {
    std::string prefix;
    int max_length = 0;
};

/* #1296: the logs folder's size cap in MiB (0 = no cap). A client keeps 1 GiB; a server keeps everything. */
inline constexpr int kDefaultClientLogCapMb = 1024;
inline constexpr int kDefaultServerLogCapMb = 0;

struct LogFilterConfig {
    uint32_t    min_level = nevr_log_level::kInfo;
    std::vector<std::string> suppress_channels;
    std::vector<std::string> suppress_patterns;
    std::vector<TruncateRule> truncate_rules;
    int         max_line_length = 500;
    bool        timestamps = true;
    bool        passthrough_to_engine = false;

    bool        console_enabled = true;
    bool        console_color = true;

    bool        file_enabled = false;
    std::string file_dir;
    bool        file_jsonl = true;

    bool        rotate_enabled = false;
    int         rotate_max_size_mb = 50;
    int         rotate_interval_min = 0;

    /* #1296: the size cap on the logs folder, in MiB. The filter uses the client's cap in a client and the server's
     * in a server (0 = no cap). Oldest run logs are deleted only past the cap, never the open one. */
    int         client_log_cap_mb = kDefaultClientLogCapMb;
    int         server_log_cap_mb = kDefaultServerLogCapMb;

    /* #2634 follow-up: the keys a YAML file names whose value does not read as the field's type, or, for a list key, that
     * is not a list. Each keeps the field's built-in default (the parser starts from it); the filter says so once per key.
     * The JSON parser throws on a value of the wrong type and so reports the whole file invalid instead, which leaves this
     * list empty. */
    std::vector<std::string> unreadable_keys;

    /* #2634 follow-up: the truncate rules a YAML file names that are left out because their max_length is absent or not a
     * positive integer, each as "truncate_patterns[<index>].max_length" (the index among the rule objects the parser read, from 0).
     * The filter says so once per rule; a dropped rule is not applied. */
    std::vector<std::string> dropped_rules;

    bool        valid = false;
};

/// The built-in defaults: the suppress lists, the truncate rules and the file output (MakeDefaultConfig in the .cpp).
LogFilterConfig MakeDefaultConfig();

/// A JSON config over the defaults. `valid` is false when the text does not parse; the caller then uses the defaults.
LogFilterConfig ParseJsonConfig(const std::string& json_str);

/// A YAML config over the defaults. Its `valid` is always true.
LogFilterConfig ParseYamlLogFilterConfig(const std::string& yaml_str);

/// True for the three keys a named YAML list replaces the default of: suppress_channels, suppress_patterns and
/// truncate_patterns. For such a key a value that is not a list keeps the default (see unreadable_keys).
bool IsListKey(const std::string& key);

}  // namespace nevr_log_filter_config

// The decisions the PC map channel (content/map_channel.cpp) makes itself, apart from the core's (core/map_channel.h): which owners a
// mount's grants name, what the mount observer takes and hands the server's join hold, what a server's group fetch does with its
// outcome, how a dedicated server's worker loops, and when the boot refuses a run. Header-only with no Win32, game or channel state, so
// a host test drives each one with fakes (tests/test_map_channel_rules.cpp). map_channel.cpp calls them with the real seams.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/config_alias.h"
#include "core/map_channel.h"
#include "core/map_fetch_queue.h"
#include "core/map_grant_ledger.h"
#include "core/map_run.h"
#include "core/resource_set_registry.h"

namespace nevr_map_channel::pc {

// The grant ledger is the core's, one rule for both platforms (core/map_grant_ledger.h).
using nevr_map_channel::GrantedOwners;
using nevr_map_channel::GrantLedger;

/// The mounted map owners and their levels, from the registry's report (a JSON array of sets): the entries whose "plugin" is "map:<id>",
/// each with the hex level hashes of its "levels" list. Anything else in the report, and a report that is not an array, is left out.
inline nevr_config_alias::OwnerLevels MountedOwners(const std::string& report_json) {
  nevr_config_alias::OwnerLevels owners;
  const nlohmann::json doc = nlohmann::json::parse(report_json, nullptr, false);
  if (!doc.is_array()) return owners;
  for (const nlohmann::json& set : doc) {
    if (!set.is_object()) continue;
    const auto plugin = set.find("plugin");
    if (plugin == set.end() || !plugin->is_string()) continue;
    const std::string owner = plugin->get<std::string>();
    if (owner.rfind(nevr_resource_sets::kMapOwnerPrefix, 0) != 0) continue;
    std::vector<std::uint64_t> levels;
    const auto listed = set.find("levels");
    if (listed != set.end() && listed->is_array()) {
      for (const nlohmann::json& level : *listed) {
        if (level.is_string()) levels.push_back(std::strtoull(level.get<std::string>().c_str(), nullptr, 16));
      }
    }
    owners.emplace_back(owner, std::move(levels));
  }
  return owners;
}

/// The mount observer's summary fields, one log line per mount: what mounted (a count), what was withdrawn, the aliases armed, the
/// map ids whose sets the mount refused (the join hold is told of them, NoteMapsRefused), and the grants and server holds kept for
/// the next mount (GrantLedger::Take with awaits). A list is comma separated, "-" when empty.
inline std::string MountSummaryFields(const MountDecision& decision, const std::vector<std::string>& refused,
                                      const GrantLedger::Taken& taken) {
  const auto list = [](const std::vector<std::string>& items) {
    std::string text;
    for (const std::string& item : items) text += (text.empty() ? "" : ",") + item;
    return text.empty() ? std::string("-") : text;
  };
  return "mounted=" + std::to_string(decision.mounted.size()) + " withdrawn=" + list(decision.withdrawn) +
         " armed=" + std::to_string(decision.armed) + " refused=" + list(refused) + " kept=" + list(taken.kept_grants) +
         " kept_holds=" + list(taken.kept_holds);
}

/// What a dedicated server's fetch of one group does with its outcome. A fetch that failed as a whole tells the join hold
/// (`note_failed`, with its reason) and mounts nothing: a group never mounted holds to its timeout, a mounted one goes ahead on
/// what is mounted unless a hold for an update or another group still stands (nevr_maps::FailedCheckHeldFor). Any other outcome
/// mounts the group (`mount`), records it for the hold's release (the ledger), then registers its grants (`install`); when maps
/// of its own failed (nevr_maps::MountsWhatStored), what stored mounts the same way and `note_partial` names the failed maps, so
/// a server hosts the rest of its group. Returns `report` unchanged. Ported from C-Luddy's FetchServerGroup (fdfd7346e).
template <class NoteFailed, class Mount, class Install, class NotePartial>
nevr_maps::FetchReport FinishServerGroup(const std::string& group, const nevr_maps::FetchReport& report, GrantLedger& ledger,
                                         NoteFailed&& note_failed, Mount&& mount, Install&& install, NotePartial&& note_partial) {
  if (!nevr_maps::MountsWhatStored(report)) {
    note_failed(group, report.reason);
    return report;
  }
  const nevr_maps::MountReport mounted = mount(group);
  ledger.Hold(group, mounted);
  install(mounted);
  if (report.only_maps_failed) note_partial(group, report.failed_maps);
  return report;
}

/// A dedicated server's worker: while `keep_going`, waits up to `wait_ms` for a requested group and runs the oldest through `fetch`.
template <class KeepGoing, class Fetch>
void RunServerPass(nevr_maps::GroupFetchQueue& queue, KeepGoing&& keep_going, std::uint32_t wait_ms, Fetch&& fetch) {
  while (keep_going()) {
    if (!queue.WaitForRequest(wait_ms)) continue;
    queue.RunNext(fetch);
  }
}

enum class BootRefusal { kNone, kUnsupportedGameBuild, kNoRoot };

/// Why the boot refuses to run the channel. Only a run the core decided to start (Start::kRun) can be refused: the game build the map
/// hooks are for is checked first (`supported_build` is called only then), then the nEVR root.
template <class SupportedBuild>
BootRefusal PreflightRefusal(Start start, SupportedBuild&& supported_build, bool root_empty) {
  if (start != Start::kRun) return BootRefusal::kNone;
  if (!supported_build()) return BootRefusal::kUnsupportedGameBuild;
  if (root_empty) return BootRefusal::kNoRoot;
  return BootRefusal::kNone;
}

}  // namespace nevr_map_channel::pc

// The mount observer's grant ledger (ADR 0048 decision 16): which map owners the worker granted that no registry mount has decided yet,
// and the server's group holds that wait for the mount that takes them. One rule for the PC (runtime/content/map_channel.cpp) and the
// Quest (quest/cdn/map_service.cpp). Header-only, no platform code.
#pragma once

#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "core/map_run.h"
#include "core/resource_set_registry.h"

namespace nevr_map_channel {

/// The registry owners ("map:<id>") a mount granted: one per id in `report.mounted`, in order. Maps kept from an earlier mount, deferred,
/// skipped or refused are not granted, so no withdrawal check is owed for them.
inline std::vector<std::string> GrantedOwners(const nevr_maps::MountReport& report) {
  std::vector<std::string> owners;
  owners.reserve(report.mounted.size());
  for (const std::string& id : report.mounted) owners.push_back(std::string(nevr_resource_sets::kMapOwnerPrefix) + id);
  return owners;
}

/// What the worker has granted that the mount observer has not decided yet, and the server's fetched groups whose join hold waits for the
/// mount that takes them. Any thread (the observer runs on the mounting thread, the grants on the worker). The PC's map channel and the Quest's map service
/// (quest/cdn/map_service.cpp) both keep one: the Quest's first mount may come after several grants, when the game's manifest is late (#2764).
class GrantLedger {
 public:
  struct Taken {
    std::vector<std::string> granted;                                    // owners granted since the last Take
    std::vector<std::pair<std::string, nevr_maps::MountReport>> holds;  // groups whose hold is released once this mount ran
    std::vector<std::string> kept_grants;  // owners Take(awaits) left for the next mount: their sets wait for it
    std::vector<std::string> kept_holds;   // the groups of the server holds it left for the next mount
  };

  void Grant(const nevr_maps::MountReport& report) {
    std::vector<std::string> owners = GrantedOwners(report);
    std::lock_guard<std::mutex> lock(mutex_);
    for (std::string& owner : owners) granted_.push_back(std::move(owner));
  }

  void Hold(const std::string& group, const nevr_maps::MountReport& report) {
    std::lock_guard<std::mutex> lock(mutex_);
    holds_.emplace_back(group, report);
  }

  /// Hands over everything and empties the ledger: each mount decides only the grants made since the one before it.
  Taken Take() {
    return Take([](const std::string&) { return false; });
  }

  /// As Take(), but an owner `awaits` names (its set is registered and waits for the next later mount, which the running mount did
  /// not take) stays in the ledger for the next Take, and so does each hold whose mount granted such an owner: the running mount's
  /// decision would withdraw a map about to be served, or release joins into it. Ported from C-Luddy's AwaitsLaterMount (65abd5844).
  template <class Awaits>
  Taken Take(Awaits&& awaits) {
    Taken taken;
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> kept;
    for (std::string& owner : granted_) (awaits(owner) ? kept : taken.granted).push_back(std::move(owner));
    taken.kept_grants = kept;
    granted_.swap(kept);
    std::vector<std::pair<std::string, nevr_maps::MountReport>> held;
    for (auto& hold : holds_) {
      bool waits = false;
      for (const std::string& owner : GrantedOwners(hold.second)) waits = waits || awaits(owner);
      if (waits) taken.kept_holds.push_back(hold.first);
      (waits ? held : taken.holds).push_back(std::move(hold));
    }
    holds_.swap(held);
    return taken;
  }

 private:
  std::mutex mutex_;
  std::vector<std::string> granted_;
  std::vector<std::pair<std::string, nevr_maps::MountReport>> holds_;
};

}  // namespace nevr_map_channel

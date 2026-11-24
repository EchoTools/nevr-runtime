/* The four EchoCombat tac-mod scripts the package carries for the manifest that has no `scripts` list (docs/adr/0045-cdn-texture-delivery.md
 * decisions 4, 5 and 7).
 *
 * The CDN's v1 manifest declares the four script records of `combat_content` but lists no `scripts`, so the gate refuses the label
 * (script_undelivered, cdn_script_gate.h) and none of it mounts. A manifest that lists none for the label, whichever key answered (the
 * default key's, or the v1 fallback after a 404 on v2/manifest.json.zst), gets this table as the label's `scripts` list: it is read into
 * the manifest's ScriptEntry rows (Manifest::scripts), and the registrar and the gate take it from there, unchanged
 * (cdn_scripts.h, cdn_script_gate.h). No script byte is in the package:
 * the registrar makes each copy on the device from the player's own stock file, and no stock file is ever written.
 *
 * The values. `stock_sha256` is the SHA-256 of the stock script file, which the registrar checks before it copies (stock_hash). Computed
 * over the files of one Echo Arena install, <install>/bin/win10/scripts/: 6a0f689e5b91c666.dll (116736 bytes),
 * 190ed14fe3da5ed1.dll (80384 bytes), b87ba2039b049d5e.dll (55808 bytes). That install's echovr.exe has the sha256 that
 * tools/verify_pe_contract.py pins for the supported PC build (b6d08277...a52043), so the values hold for that build. A stock script
 * of another game build would need new values; the registrar then refuses the label stock_hash and the label stays off, as without
 * this table. An empty or malformed value is never turned into a row (ApplyBundledScripts): the label is left as it is.
 *
 * Which manifests. Only a label the manifest names whose `scripts` list is empty (any platform) is filled: a manifest that lists
 * scripts for the label (v2) wins and the table is not read. Only rows of the plan's platform are read, and only for a script the label's
 * own records name.
 *
 * Pure: no file system, no Log(). The caller says what happened (cdn_run.cpp, event `cdn_scripts_bundle`).
 */
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

#include "cdn/cdn_format.h"
#include "cdn/cdn_manifest.h"
#include "core/resource_set_registry.h"

namespace nevr_cdn {

// The label whose scripts the table lists.
inline constexpr const char* kBundleLabel = "combat_content";

struct BundledScript {
  const char* platform;
  std::uint64_t name;          // the copy the game loads, scripts\<name>.dll
  std::uint64_t stock_source;  // the player's own stock script it is copied from
  const char* stock_sha256;    // 64 lowercase hex characters
};

inline constexpr BundledScript kCombatScripts[] = {
    // Overcharge (mp_combat_ability_buff), a copy of the heal script.
    {"windows-x86_64", 0x4b65d1b0088d2682ULL, 0x6a0f689e5b91c666ULL, "6f9f759406fce8008951353ec66b38c1d66ccb49074304abde1cea8918317e94"},
    // Dot Field (mp_combat_grenade_dot_trigger), a copy of the stock detonator.
    {"windows-x86_64", 0x4e8af51fe7d6af8cULL, 0x190ed14fe3da5ed1ULL, "9f2ea50b1fed927406d802308ea16de94135b8e21b20e3dca8385cdc0703c36e"},
    // Umbral Veil (mp_combat_ability_smoke), a copy of the stock barrier.
    {"windows-x86_64", 0x94ba7ca09dcf7b0bULL, 0xb87ba2039b049d5eULL, "c24170ec292ae30d8d8923348b2dbbf9bd4db4bf79d3f922623bb0d2e1129a2b"},
    // Neutron (mp_combat_ability_point), a copy of the same stock barrier.
    {"windows-x86_64", 0x94ba7ca39fc97e1aULL, 0xb87ba2039b049d5eULL, "c24170ec292ae30d8d8923348b2dbbf9bd4db4bf79d3f922623bb0d2e1129a2b"},
};
inline constexpr std::size_t kCombatScriptCount = sizeof(kCombatScripts) / sizeof(kCombatScripts[0]);

// What ApplyBundledScripts did: `added` rows appended; `withheld` rows of this platform that named a script of the label but had no valid
// stock_sha256 (none is added for them); `skipped` says why nothing was read when the label was left alone ("" when it was read).
struct BundleOutcome {
  std::size_t added = 0;
  std::size_t withheld = 0;
  const char* skipped = "";
};

inline constexpr const char* kBundleNoLabel = "no_label";
inline constexpr const char* kBundleManifestLists = "manifest_lists_scripts";

namespace bundle_detail {

// Whether the label's records (entries and records of 0 bytes, for this platform) name `name` as a script.
inline bool LabelNamesScript(const Manifest& manifest, const Platform& platform, const std::string& label, std::uint64_t name) {
  for (const Entry& e : manifest.entries) {
    if (e.label == label && e.platform == platform.name && e.type == nevr_resource_sets::kScriptType && e.name == name) return true;
  }
  for (const EmptyRecord& z : manifest.empties) {
    if (z.label == label && (z.platform.empty() || z.platform == platform.name) && z.type == nevr_resource_sets::kScriptType &&
        z.name == name)
      return true;
  }
  return false;
}

}  // namespace bundle_detail

// Appends to `manifest.scripts` one ScriptEntry for each row of `rows` that is for `platform`, names a script `label` has a record for,
// and carries a valid stock_sha256. Nothing is read when the manifest has no such label or lists scripts for it already.
inline BundleOutcome ApplyBundledScripts(Manifest& manifest, const Platform& platform, const std::string& label, const BundledScript* rows,
                                         std::size_t count) {
  BundleOutcome out;
  if (std::find(manifest.labels.begin(), manifest.labels.end(), label) == manifest.labels.end()) {
    out.skipped = kBundleNoLabel;
    return out;
  }
  for (const ScriptEntry& s : manifest.scripts) {
    if (s.label == label) {
      out.skipped = kBundleManifestLists;
      return out;
    }
  }
  for (std::size_t i = 0; i < count; ++i) {
    const BundledScript& row = rows[i];
    if (std::string(row.platform) != platform.name) continue;
    if (!bundle_detail::LabelNamesScript(manifest, platform, label, row.name)) continue;
    if (!IsSha256Hex(row.stock_sha256)) {
      ++out.withheld;
      continue;
    }
    manifest.scripts.push_back(ScriptEntry{label, row.platform, row.name, row.stock_source, row.stock_sha256});
    ++out.added;
  }
  return out;
}

}  // namespace nevr_cdn

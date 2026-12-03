#pragma once

// The host's half of self-update, first part: the swap (docs/adr/0024-pc-self-update.md, section 4).
//
// Once per start, before RuntimeLoader::Load probes the runtime path, the host looks for update\ in the nevr root. When it
// does not exist the host does nothing and writes nothing. When it does:
//   1. the host takes update\lock (exclusive, delete on close), retrying for up to 30 s, and keeps it until the
//      runtime is mapped (RuntimeLoader::Load releases it before initialize);
//   2. an interrupted swap (update\swap.json) is recovered: phase out or in is undone to the last whole state, phase
//      done finishes its cleanup; a journal that does not parse stops the game (reason bad_journal), and so does one
//      that cannot be opened (journal_unreadable, with the Win32 error);
//   3. a staged release (update\staged.json) is checked again (confined names, size, sha256, the Authenticode
//      verifier with the host's policy); a file that fails is discarded and counted, the third discard quarantines;
//   4. it is swapped in only when no other process has the root's runtime mapped and no staged file would replace a
//      file self-update does not own: the journal is written, the owned files move to update\previous\<from>\, the
//      staged files move into the root, then update\state.json (owned), update\pending.json (boot_attempts 1) and
//      the cleanup.
// No folder the swap moves into, makes or deletes from is followed when it is a link (reason reparse_point, with the
// folder), and a file the host cannot open is never taken for a damaged one.
// Every outcome is one update_swap record in the run's main log (tag NEVR.HOST).
//
// The second part (#2105, ADR 0024 section 6) is a release that is pending, swapped in and not yet confirmed started
// (update\pending.json):
//   * at every start the host decides what to do with it. A release that failed (failed_reason), that crashed
//     (update\crashed) or that had two starts and no confirmation (boot_attempts 2) is rolled back before anything loads:
//     under a `rollback` journal each file of the pending release moves to update\failed\<to>\, each file of
//     update\previous\<from>\ comes back, and state.json quarantines the failed release. Otherwise the start is one more
//     try (boot_attempts + 1) and the pending release loads. A rollback and a count wait while another process has the
//     root's runtime mapped, so a second start inside the first one's trial cannot condemn the release;
//   * a staged release waits while one is pending (it would move an unconfirmed release over the last confirmed one);
//   * RollBackInProcess puts the previous release back in the same start for a pending runtime that never ran (refused,
//     absent, not loadable), and MarkPendingFailed records failed_reason for one that was mapped and failed, so the next
//     start rolls back;
//   * a rollback is never undone: an interrupted one is completed by the next start.
// The host tells the runtime it can do all this in NevrHostContext::capabilities (core/runtime_abi.h).
//
// No folder the swap moves into, makes or deletes from is followed when it is a link (reason reparse_point, with the
// folder), and a file the host cannot open is never taken for a damaged one.
// Every outcome is one update_swap or update_rollback record in the run's main log (tag NEVR.HOST).

#include "core/update/engine_start.h"
#include "core/update/fs.h"
#include "runtime/host/bootstrap_diagnostics.h"

#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>

namespace nevr_host {

/// update\lock: one holder at a time across every process that shares the nevr root (ADR 0024, section 4.1). The lock is
/// the Win32 FsLock the start takes through the host's UpdateFs (update_swap.cpp).
class UpdateLock {
 public:
  UpdateLock() = default;
  UpdateLock(const UpdateLock&) = delete;
  UpdateLock& operator=(const UpdateLock&) = delete;
  ~UpdateLock();

  /// Take `<update_dir>\lock` with share mode 0 and delete-on-close, trying every `step_ms` for up to `timeout_ms`.
  bool Acquire(const wchar_t* update_dir, DWORD timeout_ms, DWORD step_ms) noexcept;
  void Release() noexcept;
  bool Held() const noexcept { return lock_ != nullptr; }
  /// The slot the engine takes the lock into (engine_start.h, StartContext::lock). Used by the start only.
  std::unique_ptr<nevr_update::FsLock>* Slot() noexcept { return &lock_; }

 private:
  std::unique_ptr<nevr_update::FsLock> lock_;
};

/// How long a start waits for update\lock, and how often it tries (ADR 0024, section 4.1): the engine's definition.
using nevr_update::kUpdateLockStepMs;
using nevr_update::kUpdateLockTimeoutMs;
/// Discards of one release after which it is quarantined (ADR 0024, section 4.3): the engine's definition.
using nevr_update::kDiscardsToQuarantine;

/// The host's names for the engine's start result (engine_start.h): the action, the reason and the pending flag.
using UpdateAction = nevr_update::StartAction;
using UpdateResult = nevr_update::StartResult;

/// The step ADR 0024 section 4 runs at every start. `runtime_path` is the path RuntimeLoader::Load will probe
/// (`<root>\nevr-runtime.dll`); its folder is the root. Writes its records through `diagnostics`. Never throws.
UpdateResult RunUpdateAtStart(const wchar_t* runtime_path, BootstrapDiagnostics& diagnostics,
                                   UpdateLock& lock) noexcept;

/// R1 (ADR 0024, section 6): the pending release's runtime never ran (refused, absent, not loadable), so the previous
/// release is put back and the same start loads it. Takes the lock again (the load released it) and keeps it on kLoad,
/// for the load that follows to release once the runtime is mapped. `reason` is the load outcome's name.
/// kStop: the start cannot go on, with the cause in `reason`. These leave the failed release in the root, and then it
/// is marked (`failed_reason` in pending.json, the first failure stays) so the next start tries again: no_previous,
/// previous_unverified, rollback_blocked (a link, a stranger's file, an unreadable previous file), runtime_in_use,
/// runtime_not_writable, and a rollback that could not move a file (move_failed; its journal is completed first).
/// Not marked, because the record cannot be read or written, or the root is not in a state a mark helps: lock_timeout,
/// reparse_point (update\ itself, or update\staging, previous, failed or plugins\ is a link), a recovery of an earlier
/// journal that stops or leaves its journal in place (the recovery's own result is returned), state_unreadable and
/// pending_unreadable. Never throws.
UpdateResult RollBackInProcess(const wchar_t* runtime_path, BootstrapDiagnostics& diagnostics, UpdateLock& lock,
                               const char* reason) noexcept;
/// R1 for a runtime that was mapped and then failed (missing entry, null descriptor, ABI rejected, initialize failed):
/// it stays mapped (production never frees it), so the rollback is the next start's. Writes `failed_reason` into
/// update\pending.json under the lock. True when it was written. Never throws.
bool MarkPendingFailed(const wchar_t* runtime_path, BootstrapDiagnostics& diagnostics, UpdateLock& lock,
                       const char* reason) noexcept;

/// The Win32 UpdateFs and ArtifactVerifier a start binds (this file's HostFs and HostVerifier), for the host's fetch of an absent
/// runtime (runtime_fetch.h): the same calls, and the same verdict (the size and sha256 asked, then the signature under
/// HostVerifyPolicy, with no allowance for an unsigned file in any build). Null only when out of memory.
std::unique_ptr<nevr_update::UpdateFs> MakeHostFs() noexcept;
std::unique_ptr<nevr_update::ArtifactVerifier> MakeHostVerifier() noexcept;

/// The nevr root of `runtime_path` (the path without its last element), in UTF-8, the spelling the engine's paths use. False
/// when it does not convert.
bool RootOfRuntime(const wchar_t* runtime_path, std::string* root) noexcept;

#if defined(NEVR_HOST_TESTING)
/// Test seam: the lock wait (production: kUpdateLockTimeoutMs, kUpdateLockStepMs). Zero restores the defaults.
void SetUpdateLockTimingForTest(DWORD timeout_ms, DWORD step_ms) noexcept;
/// Test seam: called after each step of a swap or a recovery that changes the disk (a journal write, a move, a file
/// removed), with its 1-based number. When it returns true the start ends right there, as a kill would end it.
void SetUpdateStepHookForTest(bool (*hook)(int step)) noexcept;
/// Test seam: the `move_number`-th file move of a start fails with `error` (0: none), as a move to another volume does.
void SetUpdateMoveFailureForTest(int move_number, DWORD error) noexcept;
#endif

}  // namespace nevr_host

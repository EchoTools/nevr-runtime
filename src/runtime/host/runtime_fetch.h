#pragma once

// The host's steps before the self-update start (docs/adr/0012-static-install-root.md, "A missing runtime is fetched";
// docs/adr/0024-pc-self-update.md, sections 2 and 7): the launch option -set-nevr-release-channel, then the fetch of an absent
// nevr-runtime.dll. The decisions are core/update/fetch_start.h's; this file binds its edges to Win32: the host's UpdateFs and
// verifier (update_swap.h MakeHostFs, MakeHostVerifier), the run log (BootstrapDiagnostics), and the core installer's
// `pc stage`, run as a child process from the folder of BugSplat64.dll with its output read from a pipe.
//
// Runs at the rendezvous (RuntimeLoader::LoadAtStart), never under the loader lock: it starts a process and waits for it.

#include "core/update/fetch_start.h"
#include "runtime/host/bootstrap_diagnostics.h"

#include <windows.h>

namespace nevr_host {

/// The launch option, then the fetch, for the runtime at `runtime_path` (<root>\nevr-runtime.dll). `dev_root` is true when the
/// root came from a development build's NEVR_ROOT. `host_dir` is the folder of BugSplat64.dll, where install-nevr-runtime.exe is
/// looked for (null: none). The command line is this process's (GetCommandLineA, the string the game parses). Never throws.
nevr_update::FetchResult PrepareRuntimeAtStart(const wchar_t* runtime_path, bool dev_root, const wchar_t* host_dir,
                                               BootstrapDiagnostics& diagnostics) noexcept;

#if defined(NEVR_HOST_TESTING)
/// Test seam: the core installer PrepareRuntimeAtStart runs. Null (the default in the test targets, whose harnesses start with
/// no runtime on purpose and expect runtime_absent) does nothing; a runner set here is used in place of the child process, with
/// the host's own UpdateFs, verifier and records, so a test drives RuntimeLoader::LoadAtStart through the real fetch.
/// Production always runs the child process.
void SetStageRunnerForTest(nevr_update::StageRunner* runner) noexcept;
#endif

}  // namespace nevr_host

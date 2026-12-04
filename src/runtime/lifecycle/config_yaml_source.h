// config_yaml_source.h: the file-system half of the config.yaml choice (#1255; the decision is config_yaml_choice.h).
//
// Reads the nevr root and the command-line values, probes the files, and logs a game-folder `_local\config.yaml` that is
// not loaded, with the place it is read from. It reads nothing in the game folder and writes nothing there or elsewhere
// outside the nevr root: the game-folder file is never opened, copied, modified or deleted. Paths are UTF-8; every Win32
// call is the wide one.
#pragma once

#include <string>

#include "runtime/lifecycle/config_yaml_choice.h"

namespace nevr_config_yaml {

/// The Win32 file probes: GetFileAttributesW, and CreateFileW for reading.
Probe RealProbe();

/// The whole of `path` through CreateFileW (so a non-ASCII path reads). False with the Win32 error when it cannot be read.
/// Called only on the file the decision chose (`-config-file` or the root's), never on a game-folder file.
bool ReadWholeFile(const std::string& path, std::string* bytes, unsigned long* error);

/// The decision and the log line for a game-folder config.yaml that is not loaded: a Warning that names the file and the
/// place the runtime reads it from. The game-folder file is probed for existence only.
Choice Resolve(const Inputs& inputs, const Probe& probe);

/// Fills the places of this process into `inputs`: the nevr root under %LOCALAPPDATA% and the three game-folder paths beside
/// `game_module_dir` (the folder of the game module, ending in a separator). The command-line fields are the caller's.
void AddProcessPaths(const std::string& game_module_dir, Inputs* inputs);

}  // namespace nevr_config_yaml

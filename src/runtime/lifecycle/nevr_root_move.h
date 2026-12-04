// nevr_root_move.h: the one-time move of nEVR's own files into the nevr root (ADR 0012 "The one-time move", #857), and the
// log lines for the game folder's files the runtime does not load.
//
// Older releases wrote the run log, crash record and cosmetic packages under %LOCALAPPDATA%\EchoVR. The first run that
// finds those files moves them to %LOCALAPPDATA%\nevr\echovr and writes nothing in the folders it took them from: no note is left
// behind, in the game folder or in the original game's own folder. What the move did is in the log (one [NEVR.ROOT] line per file).
// The move never overwrites a file already in the root, is safe to run twice, leaves a file where it is (with an event saying why)
// when it cannot move it, and deletes nothing that it did not move.
//
// The game folder is never read for nEVR's files. The sign-in cache in the install's _local folders and the plugins\ folder beside
// the game executable are only listed (their names, never their bytes): each file found is an event of kNotLoaded, logged with the
// place the runtime reads it from, and nothing is copied or moved from them.
//
// Run() takes every folder as an input and returns what it did, so the tests drive it against a temp tree; RunAndLog() is the one
// call the runtime makes.
#pragma once

#include <string>
#include <vector>

namespace nevr_root_move {

enum class Outcome {
  kMoved,           // from -> to
  kLeftRootHasIt,   // from stays: `to` already exists in the root, and the move never overwrites
  kLeftMoveFailed,  // from stays: the move failed (error); a later run tries again
  kRootUnavailable, // the root could not be created (error); nothing was moved
  kNotLoaded        // from is a game-folder file: named, never read, copied or moved; `to` is the place the runtime reads it from
};

struct Event {
  Outcome outcome;
  std::wstring from;
  std::wstring to;
  unsigned long error;
};

struct Inputs {
  std::wstring root;                     // %LOCALAPPDATA%\nevr\echovr; empty: nothing is done
  std::vector<std::wstring> local_dirs;  // the install's _local folders, nearest first: their sign-in cache is named, not read
  std::wstring legacy_logs_dir;          // %LOCALAPPDATA%\EchoVR\logs
  std::wstring legacy_cosmetics_dir;     // %LOCALAPPDATA%\EchoVR\cosmetics\v1\packages
  std::wstring legacy_plugins_dir;       // the plugins\ folder next to the game executable: its files are named, not loaded
};

// True for the names nEVR's own writers give a file in the legacy logs folder: the run log (nevr-<timestamp>.jsonl, or .log with
// the plain-text format) and the crash record (nevr-crash-<run id>.txt). Nothing else in that folder is ours.
bool IsNevrLogFileName(const std::wstring& name);

std::vector<Event> Run(const Inputs& inputs);

// Inputs from %LOCALAPPDATA% and the folder of the game executable.
Inputs InputsFromEnvironment();

// Run(InputsFromEnvironment()), one Log() line per event and one summary line naming the root. Boot phase safe (Log() routes
// through the boot tee there).
void RunAndLog();

}  // namespace nevr_root_move

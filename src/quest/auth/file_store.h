#pragma once
// POSIX (Android) adapters: the credential cache file and the "where to log in" link file.

#include "quest/auth/session.h"

#include <string>

namespace nevr::quest_auth {

// The login link is not a long-lived secret and the player has to be able to read it, so
// it goes to the app's external files directory (/sdcard is FUSE: the file mode bits are
// not enforced there, so nothing long-lived may be written to it).
inline constexpr char kQuestFilesDir[] = "/sdcard/Android/data/com.readyatdawn.r15/files/";
inline constexpr char kCredentialsFileName[] = ".credentials.json";
inline constexpr char kLoginLinkFileName[] = "device_login.txt";

// The refresh token is a long-lived credential: it lives in the app-internal directory
// (/data/user/<user>/<package>/files), where Android enforces owner-only access. The package
// is taken from the process's own command line and the Android user from its uid
// (uid / nevr_quest::app_files::kAidUserOffset, app_files_rules.h), so a secondary user gets its own directory;
// user 0's /data/user/0 is what /data/data points at. Returns "" when the command line does not look like a package
// name (a ":service" process, an unexpected launcher); the caller must not fall back to external storage.
std::string AppInternalFilesDirFromCmdline(const std::string& cmdline, unsigned uid);
std::string AppInternalFilesDir();

// Reads/writes `<dir>/.credentials.json`. Save writes a fresh sibling temp file (created
// exclusively, mode 0600, never through a symlink), fsyncs it, renames it over the target
// and fsyncs the directory, so a crash or a full disk mid-write leaves the previous file
// whole. Load refuses a symlink. An empty path means "no private directory": both
// operations fail and say so.
class FileCredentialStore : public CredentialStore {
 public:
  FileCredentialStore(std::string path, nevr::auth::LogSink log);
  CachedAuthToken Load(uint64_t now) override;
  bool Save(const CachedAuthToken& auth) override;

 private:
  std::string path_;
  nevr::auth::LogSink log_;
};

// The "file" mechanism of the sign-in prompt (#2927): no file is written. Present removes a stale device_login.txt
// left by an older build, so an old code does not stay on the headset, and logs one Info JSON line,
// {"event":"login_prompt","mechanism":"file","result":"shown","url":...,"expires_unix":...}. The code is added to
// that line only when `logCode` is set: a development build (nevr_build::kIsDev, set by the caller) logs it; a
// release build never does, because the code is the poll credential for its five minutes (session.cpp).
class FileLinkPresenter : public LinkPresenter {
 public:
  FileLinkPresenter(std::string path, nevr::auth::LogSink log, bool logCode = false);
  intptr_t Present(const LoginPrompt& prompt) override;
  void Clear() override;

 private:
  std::string path_;
  nevr::auth::LogSink log_;
  bool logCode_;
};

std::string JoinPath(const std::string& dir, const std::string& name);

}  // namespace nevr::quest_auth

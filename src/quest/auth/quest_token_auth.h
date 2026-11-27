#pragma once
// Quest entry point for token auth: the Android collaborators (libcurl over the system
// CA store, the credential cache in the app-internal directory, the sign-in prompt as the
// login-link file under the external files dir and as the game's login-error text, SystemClock)
// wired into a Session. The sentinel's constructor sequence creates and starts it (production_steps.cpp,
// QuestTokenAuth::Create), and TokenIdentitySource (integration/identity_source.h) hands its token to the login hook
// (nevr_quest_login::TryInstallLoginHook, called from production_steps.cpp, LoginAction).

#include "quest/auth/curl_http.h"
#include "quest/auth/file_store.h"
#include "quest/auth/prompt_presenters.h"
#include "quest/auth/session.h"

#include <memory>
#include <string>
#include <vector>

namespace nevr::quest_auth {

inline constexpr char kDefaultLoginUrl[] = "https://echovrce.com/device";

struct QuestAuthConfig {
  std::string base_url;  // public nakama HTTP endpoint
  std::string http_key;  // public RPC key (a credential for the RPC; never logged)
  // Login link (readable by the player, not a long-lived secret).
  std::string files_dir = kQuestFilesDir;
  // Refresh-token cache. Empty = derive /data/user/<uid/100000>/<package>/files from the process; if
  // that fails the login still runs but is not persisted, and the log says so.
  std::string credentials_dir;
  std::string login_url = kDefaultLoginUrl;
  std::vector<std::string> ca_dirs = AndroidCaDirs();
  // #2927: the sign-in code goes to the run log in a development build only. The caller sets it from nevr_build::kIsDev; a
  // release build never logs the code (the file mechanism, file_store.h).
  bool log_device_code = false;
};

class QuestTokenAuth {
 public:
  // Construction allocates and reads /proc/self/cmdline, so it can fail; it is a noexcept factory
  // for the caller that lives in game/loader frames. Returns nullptr, with the reason sent to `log`
  // (when the sink itself still works), instead of throwing.
  static std::unique_ptr<QuestTokenAuth> Create(QuestAuthConfig config, nevr::auth::LogSink log) noexcept;
  ~QuestTokenAuth();

  // Every call below is noexcept and catches std::exception itself: the hook that will call them
  // from game frames must never see an exception cross that boundary. A failure is logged and
  // reported as "no token" / a Failed snapshot.
  //
  // Returns at once; the login runs on a worker thread named "nevr-auth".
  void Start() noexcept;
  void Stop() noexcept;
  std::string Token() const noexcept;
  uint64_t DiscordId() const noexcept;
  Snapshot Get() const noexcept;

 private:
  QuestTokenAuth(QuestAuthConfig config, nevr::auth::LogSink log);
  void ReportFailure(const char* what, const char* where) const noexcept;

  nevr::auth::LogSink log_;
  SystemClock clock_;
  CurlHttpClient http_;
  FileCredentialStore store_;
  // The player is told where to sign in by every mechanism at once (prompt_presenters.h):
  // the run log's login_prompt record (#2927: no file is written) and the game's login-error text.
  FileLinkPresenter file_presenter_;
  GameTextPresenter game_presenter_;
  FanOutPresenter presenter_;
  Session session_;
};

}  // namespace nevr::quest_auth

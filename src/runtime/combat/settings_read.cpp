#include "runtime/combat/settings_read.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "core/combat_balance/balance_values.h"
#include "core/logging.h"
#include "runtime/combat/shipped_settings.h"
#include "runtime/lifecycle/service_config.h"

namespace nevr_combat::settings_read {
namespace {

std::mutex g_lock;
std::map<std::string, std::string> g_shipped;  // "section.key" -> the shipped value
std::map<std::string, bool> g_logged;          // "section.key" -> its source line was written
SourceCounts g_counts;

void LogSourceOnce(const std::string& name, const char* source, const char* value) {
  std::lock_guard<std::mutex> lock(g_lock);
  if (!g_logged.emplace(name, true).second) return;
  if (source[0] == 'c') {
    ++g_counts.config;
  } else if (source[0] == 's') {
    ++g_counts.shipped;
  } else {
    ++g_counts.code;
  }
  Log(EchoVR::LogLevel::Debug, "[NEVR.COMBAT] setting %s=%s source=%s", name.c_str(),
      value != nullptr ? value : "(code)", source);
}

const char* Value(const char* section, const char* key) {
  if (section == nullptr || key == nullptr) return nullptr;
  const std::string name = std::string(section) + "." + key;
  if (const char* v = NevrCfgCombatValue(("settings." + name).c_str())) {
    LogSourceOnce(name, "config.yaml", v);
    return v;
  }
  const char* shipped_value = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_lock);
    auto it = g_shipped.find(name);
    if (it == g_shipped.end()) {
      static const nlohmann::json settings = nlohmann::json::parse(nevr_combat::balance::kCombatWeaponSettings, nullptr, false);
      if (const std::optional<std::string> shipped = nevr_combat::ShippedSetting(settings, section, key)) {
        it = g_shipped.emplace(name, *shipped).first;
      }
    }
    if (it != g_shipped.end()) shipped_value = it->second.c_str();
  }
  LogSourceOnce(name, shipped_value != nullptr ? "shipped" : "code", shipped_value);
  return shipped_value;
}

}  // namespace

const char* Text(const char* section, const char* key) { return Value(section, key); }

int Int(const char* section, const char* key, int fallback) {
  const char* v = Value(section, key);
  if (v == nullptr || *v == '\0') return fallback;
  char* end = nullptr;
  const long n = std::strtol(v, &end, 10);
  return end == v ? fallback : static_cast<int>(n);
}

DWORD String(const char* section, const char* key, const char* fallback, char* out, DWORD size) {
  if (out == nullptr || size == 0) return 0;
  const char* v = Value(section, key);
  const char* text = v != nullptr ? v : (fallback != nullptr ? fallback : "");
  const int n = std::snprintf(out, size, "%s", text);
  return n < 0 ? 0 : static_cast<DWORD>(static_cast<DWORD>(n) < size ? n : size - 1);
}

SourceCounts Sources() {
  std::lock_guard<std::mutex> lock(g_lock);
  return g_counts;
}

}  // namespace nevr_combat::settings_read

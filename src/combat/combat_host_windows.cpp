// The PC edge of the combat core's port: see combat/combat_host_windows.h and docs/quest/combat/combat_host.md.
#include "combat/combat_host_windows.h"

#include <winsock2.h>
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <exception>

#include "combat/combat_messages.h"
#include "core/logging.h"
#include "nevr/broadcast.h"

namespace nevr_combat {

// The port's statuses are the plugin ABI's by value (combat_host.h), so a status converts with a cast.
static_assert(static_cast<std::int32_t>(HostStatus::kOk) == NEVR_BROADCAST_OK);
static_assert(static_cast<std::int32_t>(HostStatus::kNotReady) == NEVR_BROADCAST_NOT_READY);
static_assert(static_cast<std::int32_t>(HostStatus::kBadArgument) == NEVR_BROADCAST_BAD_ARGUMENT);
static_assert(static_cast<std::int32_t>(HostStatus::kReservedType) == NEVR_BROADCAST_RESERVED_TYPE);
static_assert(static_cast<std::int32_t>(HostStatus::kDuplicateType) == NEVR_BROADCAST_DUPLICATE_TYPE);
static_assert(static_cast<std::int32_t>(HostStatus::kSendFailed) == NEVR_BROADCAST_SEND_FAILED);
static_assert(static_cast<std::int32_t>(HostStatus::kNotOffered) == NEVR_BROADCAST_NOT_OFFERED);
// A record's level is the game's CLog level by value (combat_host.h, src/core/log_level.h).
static_assert(static_cast<std::int32_t>(LogLevel::kDebug) == static_cast<std::int32_t>(EchoVR::LogLevel::Debug));
static_assert(static_cast<std::int32_t>(LogLevel::kInfo) == static_cast<std::int32_t>(EchoVR::LogLevel::Info));
static_assert(static_cast<std::int32_t>(LogLevel::kWarning) == static_cast<std::int32_t>(EchoVR::LogLevel::Warning));
static_assert(static_cast<std::int32_t>(LogLevel::kError) == static_cast<std::int32_t>(EchoVR::LogLevel::Error));

namespace {

struct Kind {
  std::uint64_t type;
  std::string_view name;
};

// The fifteen of ADR 0050 section 4, each name without the `nevr_combat_` prefix.
constexpr std::array<Kind, kMessageTypeCount> kKinds{{
    {kItemUseType, "item_use"},
    {kVeilType, "veil"},
    {kPointType, "point"},
    {kTeleportType, "teleport"},
    {kOverchargeType, "overcharge"},
    {kDroneKilledType, "drone_killed"},
    {kMedigunBeamType, "medigun_beam"},
    {kMedigunStateType, "medigun_state"},
    {kRulesAskType, "rules_ask"},
    {kMapAskType, "map_ask"},
    {kRulesType, "rules"},
    {kMapSwitchType, "map_switch"},
    {kOverchargeUseType, "overcharge_use"},
    {kOverchargeLinkType, "overcharge_link"},
    {kOverchargeUnlinkType, "overcharge_unlink"},
}};
constexpr std::string_view kUnknownKind = "unknown";
constexpr std::string_view kLongerVerb = "received";

constexpr std::size_t LongestKindName() {
  std::size_t longest = kUnknownKind.size();
  for (const Kind& kind : kKinds) longest = kind.name.size() > longest ? kind.name.size() : longest;
  return longest;
}

constexpr std::string_view kTag = "[NEVR.COMBAT] ";
constexpr std::size_t kDecimalBytes = 24;  // 20 digits of a 64-bit value and the NUL, with room
constexpr std::size_t kEventBytes = 48;    // the longest kind name, a space, the longer verb and the NUL (checked below)
static_assert(LongestKindName() + 1 + kLongerVerb.size() < kEventBytes,
              "kEventBytes must hold the longest kind name, a space and the longer verb, so no event is cut");
constexpr std::size_t kHexTypeBytes = 24;  // "0x" and 16 digits and the NUL, with room
constexpr std::uint8_t kLastSpace = 0x20;
constexpr std::uint8_t kDelete = 0x7f;
constexpr std::uint8_t kNibbleShift = 4;
constexpr std::uint8_t kNibbleMask = 0xf;
constexpr char kHexDigits[] = "0123456789abcdef";

/// A record line in a fixed buffer: appended text is cut where the buffer ends, so a long value never overruns it.
class Line {
 public:
  void Append(std::string_view text) noexcept {
    const std::size_t room = kLineBytes - 1 - length_;
    const std::size_t take = text.size() < room ? text.size() : room;
    std::memcpy(buffer_.data() + length_, text.data(), take);
    length_ += take;
  }
  void AppendChar(char c) noexcept { Append(std::string_view(&c, 1)); }

  /// A value is written as it is unless it is empty or holds a space, a control character, `=`, `"` or `\`; then it is quoted,
  /// with `"` and `\` escaped and a control character written as \xNN (docs/standards/logging.md Rules 4 and 15).
  void AppendValue(std::string_view value) noexcept {
    bool quote = value.empty();
    for (const char c : value) {
      const auto u = static_cast<std::uint8_t>(c);
      if (u <= kLastSpace || u == kDelete || c == '"' || c == '=' || c == '\\') quote = true;
    }
    if (!quote) {
      Append(value);
      return;
    }
    AppendChar('"');
    for (const char c : value) {
      const auto u = static_cast<std::uint8_t>(c);
      if (c == '"' || c == '\\') {
        AppendChar('\\');
        AppendChar(c);
      } else if (u < kLastSpace || u == kDelete) {
        Append("\\x");
        AppendChar(kHexDigits[(u >> kNibbleShift) & kNibbleMask]);
        AppendChar(kHexDigits[u & kNibbleMask]);
      } else {
        AppendChar(c);
      }
    }
    AppendChar('"');
  }

  const char* CStr() noexcept {
    buffer_[length_] = '\0';
    return buffer_.data();
  }

 private:
  std::array<char, kLineBytes> buffer_{};
  std::size_t length_ = 0;
};

std::string_view Decimal(std::array<char, kDecimalBytes>& buffer, std::uint64_t value) noexcept {
  const int n = std::snprintf(buffer.data(), buffer.size(), "%llu", static_cast<unsigned long long>(value));
  return n > 0 ? std::string_view(buffer.data(), static_cast<std::size_t>(n)) : std::string_view();
}

std::string_view Signed(std::array<char, kDecimalBytes>& buffer, std::int32_t value) noexcept {
  const int n = std::snprintf(buffer.data(), buffer.size(), "%d", static_cast<int>(value));
  return n > 0 ? std::string_view(buffer.data(), static_cast<std::size_t>(n)) : std::string_view();
}

std::string_view HexType(std::array<char, kHexTypeBytes>& buffer, std::uint64_t value) noexcept {
  const int n = std::snprintf(buffer.data(), buffer.size(), "0x%016llx", static_cast<unsigned long long>(value));
  return n > 0 ? std::string_view(buffer.data(), static_cast<std::size_t>(n)) : std::string_view();
}

/// The host's answer as the port's status. A value the ABI does not name is no state the edge can act on: it is final for a
/// listen and a failure for a send, never kNotReady, so it is not retried.
HostStatus StatusOf(std::int32_t status) noexcept {
  if (status >= NEVR_BROADCAST_OK && status <= NEVR_BROADCAST_NOT_OFFERED) return static_cast<HostStatus>(status);
  return HostStatus::kSendFailed;
}

std::string_view StatusName(HostStatus status) noexcept {
  switch (status) {
    case HostStatus::kOk: return "ok";
    case HostStatus::kNotReady: return "not_ready";
    case HostStatus::kBadArgument: return "bad_argument";
    case HostStatus::kReservedType: return "reserved_type";
    case HostStatus::kDuplicateType: return "duplicate_type";
    case HostStatus::kSendFailed: return "send_failed";
    case HostStatus::kNotOffered: return "not_offered";
  }
  return "unknown";
}

/// What a listen that ended final means for the player's session, for the Warning's `consequence`.
std::string_view NotBoundConsequence(HostStatus status) noexcept {
  switch (status) {
    case HostStatus::kNotOffered:
      return "the host does not offer broadcast listens in this role: this listener is never bound and its messages are never received";
    case HostStatus::kBadArgument:
      return "the listener was refused as given (a zero type, a null handler or no free registration): it is never bound";
    case HostStatus::kReservedType:
      return "the type is one the host keeps for its own messages: this listener is never bound";
    case HostStatus::kDuplicateType:
      return "another handler already listens for this type: this listener is never bound";
    default:
      return "the host answered a status the edge does not retry: this listener is never bound";
  }
}

std::uint64_t SystemNowMs() noexcept { return static_cast<std::uint64_t>(GetTickCount64()); }

}  // namespace

std::string_view KindName(std::uint64_t type) noexcept {
  for (const Kind& kind : kKinds) {
    if (kind.type == type) return kind.name;
  }
  return kUnknownKind;
}

std::size_t WindowsHost::KindIndex(std::uint64_t type) noexcept {
  for (std::size_t i = 0; i < kKinds.size(); ++i) {
    if (kKinds[i].type == type) return i;
  }
  return kKinds.size();
}

WindowsHost::WindowsHost(const NevrGameContext* host, const char* role, Clock clock) noexcept
    : role_(role != nullptr ? role : "unknown"), clock_(clock != nullptr ? clock : &SystemNowMs) {
  if (host != nullptr) {
    // Only what the host's ctx_size covers exists; the rest stays zero, and the wrappers answer kNotOffered for a field past it.
    const std::size_t covered = host->ctx_size < sizeof(NevrGameContext) ? host->ctx_size : sizeof(NevrGameContext);
    std::memcpy(&ctx_, host, covered);
    ctx_.ctx_size = static_cast<std::uint32_t>(covered);
    ctx_.plugin_id = kCombatPluginId;
  }
}

std::uint64_t WindowsHost::NowMs() const noexcept { return clock_(); }

HostStatus WindowsHost::Send(std::uint64_t peer, std::uint64_t type, Bytes body) noexcept {
  if (body.size() > nevr::kBroadcastMaxBody) {
    Refuse(type, peer, body.size(), "oversize");
    return HostStatus::kBadArgument;
  }
  const HostStatus status = StatusOf(nevr::BroadcastSend(&ctx_, peer, type, body.data(), body.size()));
  if (status == HostStatus::kOk) LogMessage(Direction::kSent, type, peer, body.size());
  return status;
}

HostStatus WindowsHost::Listen(std::uint64_t type, Handler handler, void* user) noexcept {
  if (type == 0 || handler == nullptr) {
    ReportNotBound(type, HostStatus::kBadArgument, static_cast<std::int32_t>(HostStatus::kBadArgument));
    return HostStatus::kBadArgument;
  }
  if (FindSlot(type) != nullptr) {
    ReportNotBound(type, HostStatus::kDuplicateType, static_cast<std::int32_t>(HostStatus::kDuplicateType));
    return HostStatus::kDuplicateType;
  }
  Slot* slot = FindSlot(0);  // a free slot holds type 0
  if (slot == nullptr) {
    ReportNotBound(type, HostStatus::kBadArgument, static_cast<std::int32_t>(HostStatus::kBadArgument));
    return HostStatus::kBadArgument;
  }
  *slot = Slot{this, type, handler, user, SlotState::kPending};
  const std::int32_t code = nevr::BroadcastListen(&ctx_, type, &WindowsHost::Deliver, slot);
  const HostStatus status = StatusOf(code);
  switch (status) {
    case HostStatus::kOk:
      slot->state = SlotState::kBound;
      ++bound_;
      announced_ = false;
      return status;
    case HostStatus::kNotReady:
      if (pending_ == 0) pendingSinceMs_ = NowMs();
      ++pending_;
      announced_ = false;
      return status;
    default:
      *slot = Slot{};
      ReportNotBound(type, status, code);
      return status;
  }
}

PeerResult WindowsHost::AuthorityPeer() noexcept {
  std::uint64_t peer = 0;
  const HostStatus status = StatusOf(nevr::BroadcastAuthorityPeer(&ctx_, &peer));
  return PeerResult{status, status == HostStatus::kOk ? peer : 0};
}

void WindowsHost::Log(const LogRecord& record) noexcept { Write(record.level, record.event, record.fields); }

void WindowsHost::Tick() noexcept {
  if (pending_ != 0) {
    RetryPending();
    WarnIfPendingTooLong();
  }
  if (pending_ == 0 && !announced_ && bound_ != 0) {
    announced_ = true;
    std::array<char, kDecimalBytes> count{};
    const LogField fields[] = {{"listeners", Decimal(count, bound_)}};
    Write(LogLevel::kInfo, "combat broadcast bound", fields);
  }
}

void WindowsHost::RetryPending() noexcept {
  for (Slot& slot : slots_) {
    if (slot.state != SlotState::kPending) continue;
    const std::int32_t code = nevr::BroadcastListen(&ctx_, slot.type, &WindowsHost::Deliver, &slot);
    const HostStatus status = StatusOf(code);
    if (status == HostStatus::kNotReady) continue;
    --pending_;
    if (status == HostStatus::kOk) {
      slot.state = SlotState::kBound;
      ++bound_;
    } else {
      const std::uint64_t type = slot.type;
      slot = Slot{};
      ReportNotBound(type, status, code);
    }
  }
  if (pending_ == 0) pendingWarned_ = false;
}

void WindowsHost::WarnIfPendingTooLong() noexcept {
  if (pending_ == 0 || pendingWarned_) return;
  const std::uint64_t waited = NowMs() - pendingSinceMs_;
  if (waited < kPendingWarnMs) return;
  pendingWarned_ = true;
  std::array<char, kDecimalBytes> count{};
  std::array<char, kDecimalBytes> waitedText{};
  const LogField fields[] = {
      {"listeners", Decimal(count, pending_)},
      {"waited_ms", Decimal(waitedText, waited)},
      {"consequence", "the host keeps answering not ready: these listeners receive nothing yet, and the edge asks again every frame"}};
  Write(LogLevel::kWarning, "combat broadcast still pending", fields);
}

WindowsHost::Slot* WindowsHost::FindSlot(std::uint64_t type) noexcept {
  for (Slot& slot : slots_) {
    if (slot.type == type) return &slot;
  }
  return nullptr;
}

void WindowsHost::Deliver(void* slot, std::uint64_t sender, std::uint64_t type, const void* body, std::uint64_t size) noexcept {
  const Slot* registration = static_cast<const Slot*>(slot);
  if (registration == nullptr || registration->owner == nullptr || registration->handler == nullptr) return;
  registration->owner->Receive(*registration, sender, type, body, size);
}

void WindowsHost::Receive(const Slot& slot, std::uint64_t sender, std::uint64_t type, const void* body,
                          std::uint64_t size) noexcept {
  if (size > nevr::kBroadcastMaxBody) {
    Refuse(type, sender, size, "oversize");
    return;
  }
  if (size != 0 && body == nullptr) {
    Refuse(type, sender, size, "undecodable");
    return;
  }
  LogMessage(Direction::kReceived, type, sender, size);
  const Bytes bytes = size == 0 ? Bytes() : Bytes(static_cast<const std::uint8_t*>(body), static_cast<std::size_t>(size));
  slot.handler(slot.user, sender, type, bytes);
}

void WindowsHost::LogMessage(Direction direction, std::uint64_t type, std::uint64_t peer, std::uint64_t bytes) noexcept {
  std::uint64_t unlogged = 0;
  if (!messageLimiter_.Take(peer, KindIndex(type), NowMs(), &unlogged)) return;
  std::array<char, kDecimalBytes> peerText{};
  std::array<char, kDecimalBytes> bytesText{};
  std::array<char, kDecimalBytes> unloggedText{};
  const std::string_view kind = KindName(type);
  // ADR 0050 section 8 writes the event as `<kind> sent` and `<kind> received`.
  std::array<char, kEventBytes> event{};
  const char* verb = direction == Direction::kSent ? "sent" : "received";
  const int n = std::snprintf(event.data(), event.size(), "%.*s %s", static_cast<int>(kind.size()), kind.data(), verb);
  // snprintf answers the length it would have written: a cut line is never longer than the buffer, so the view stays inside it.
  const std::size_t written = n > 0 ? (static_cast<std::size_t>(n) < event.size() ? static_cast<std::size_t>(n) : event.size() - 1) : 0;
  const LogField fields[] = {{"kind", kind},
                             {"peer", Decimal(peerText, peer)},
                             {"bytes", Decimal(bytesText, bytes)},
                             {"unlogged_before", Decimal(unloggedText, unlogged)}};
  Write(LogLevel::kInfo, written != 0 ? std::string_view(event.data(), written) : std::string_view(verb), fields);
}

void WindowsHost::Refuse(std::uint64_t type, std::uint64_t peer, std::uint64_t bytes, std::string_view reason) noexcept {
  std::uint64_t suppressed = 0;
  if (!refusedLimiter_.Take(NowMs(), &suppressed)) return;
  std::array<char, kDecimalBytes> peerText{};
  std::array<char, kDecimalBytes> bytesText{};
  std::array<char, kDecimalBytes> suppressedText{};
  const LogField fields[] = {{"kind", KindName(type)},
                             {"peer", Decimal(peerText, peer)},
                             {"bytes", Decimal(bytesText, bytes)},
                             {"reason", reason},
                             {"suppressed", Decimal(suppressedText, suppressed)}};
  Write(LogLevel::kWarning, "message refused", fields);
}

void WindowsHost::ReportNotBound(std::uint64_t type, HostStatus status, std::int32_t code) noexcept {
  std::uint64_t suppressed = 0;
  if (!notBoundLimiter_.Take(NowMs(), &suppressed)) return;
  std::array<char, kHexTypeBytes> typeText{};
  std::array<char, kDecimalBytes> codeText{};
  std::array<char, kDecimalBytes> suppressedText{};
  // A listen has no peer and no body, so this line carries neither; `code` is the host's own answer (Rule 10), which a
  // status the ABI does not name would otherwise lose.
  const LogField fields[] = {{"kind", KindName(type)},
                             {"type", HexType(typeText, type)},
                             {"status", StatusName(status)},
                             {"code", Signed(codeText, code)},
                             {"suppressed", Decimal(suppressedText, suppressed)},
                             {"consequence", NotBoundConsequence(status)}};
  Write(LogLevel::kWarning, "combat broadcast not bound", fields);
}

void WindowsHost::Write(LogLevel level, std::string_view event, std::span<const LogField> fields) noexcept {
  Line line;
  line.Append(kTag);
  line.Append(event);
  line.Append(" role=");
  line.AppendValue(role_);
  for (const LogField& field : fields) {
    line.AppendChar(' ');
    line.Append(field.key);
    line.AppendChar('=');
    line.AppendValue(field.value);
  }
  try {
    ::Log(static_cast<EchoVR::LogLevel>(static_cast<std::int32_t>(level)), "%s", line.CStr());
  } catch (const std::exception&) {
    // Building the line in the logger failed (an allocation): a log record is never worth the frame, and the port's calls
    // answer a status, not an exception.
  }
}

}  // namespace nevr_combat

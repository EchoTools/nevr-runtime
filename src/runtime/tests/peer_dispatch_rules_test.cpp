// Tests for runtime/compat/peer_dispatch_rules.h (brief 10 G1a) and the typed envelope codec of runtime/compat/
// peer_message_rules.h (EncodeTyped, DecodeTyped, kMaxTypedBodyBytes): the bound of a typed body, the round trip of its
// bytes, the refusals, the handler table and the calls into it.
#include "runtime/compat/peer_dispatch_rules.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

#include "nevr/broadcast.h"

namespace pm = nevr_peer_message;

// The SDK promises a plugin the body limit the host's codec enforces: one fact with two homes, tied here. The handler a
// plugin registers is the handler the table calls, so the two types are one type.
static_assert(nevr::kBroadcastMaxBody == pm::kMaxTypedBodyBytes, "the SDK body limit is the host typed-body limit");
static_assert(std::is_same_v<NevrBroadcastHandlerFn, pm::HandlerFn>, "a plugin handler is the table handler");

namespace {

constexpr std::uint64_t kTypeA = 0x0123456789ABCDEFULL;
constexpr std::uint64_t kTypeB = 0xFEDCBA9876543210ULL;
constexpr std::uint64_t kTypeC = 0x5A5A5A5A5A5A5A5AULL;
constexpr std::uint64_t kWorstCaseType = ~std::uint64_t{0};
constexpr std::uint64_t kSenderPeer = 0x0000000000C0FFEEULL;
constexpr std::uint64_t kOtherSenderPeer = 0x0000000000BEEFULL;
constexpr std::size_t kByteValueCount = 256;
constexpr unsigned char kHighByte = 0xFF;
constexpr std::size_t kGarbageBytes = 10;
constexpr const char* kPingBody = "{\"seq\":7}";
constexpr std::uint64_t kPingSeq = 7;
constexpr std::uint64_t kPingSeqReply = 9;
constexpr const char* kOwnerA = "plugin_a";
constexpr const char* kOwnerB = "plugin_b";
constexpr const char* kOwnerReentrant = "plugin_reentrant";
constexpr std::size_t kRemovedBySecondRemoval = 0;
constexpr std::size_t kOwnerAHandlers = 2;
constexpr std::size_t kNoBytes = 0;
constexpr std::size_t kOneByte = 1;

// A body with every byte value, NUL and 0xFF among them.
std::string AllByteValues() {
  std::string body;
  for (std::size_t i = 0; i < kByteValueCount; ++i) body.push_back(static_cast<char>(static_cast<unsigned char>(i)));
  return body;
}

struct Record {
  void* user = nullptr;
  std::uint64_t sender = 0;
  std::uint64_t type = 0;
  std::uint64_t size = 0;
  bool called = false;
  std::string body;
};

void RecordDelivery(void* user, std::uint64_t sender, std::uint64_t type, const void* body, std::uint64_t size) {
  auto* rec = static_cast<Record*>(user);
  rec->called = true;
  rec->user = user;
  rec->sender = sender;
  rec->type = type;
  rec->size = size;
  if (size > 0) rec->body.assign(static_cast<const char*>(body), static_cast<std::size_t>(size));
}

void NoopHandler(void*, std::uint64_t, std::uint64_t, const void*, std::uint64_t) {}

struct Reentrant {
  pm::PeerDispatch* table = nullptr;
  std::uint64_t otherType = 0;
  pm::RegisterResult result = pm::RegisterResult::kOk;
  std::size_t removed = 0;
  std::string owner;
};

// Registers another type from inside Deliver (the table's lock must not be held here).
void RegisterAnotherFromHandler(void* user, std::uint64_t, std::uint64_t, const void*, std::uint64_t) {
  auto* r = static_cast<Reentrant*>(user);
  r->result = r->table->Register(kOwnerReentrant, r->otherType, &NoopHandler, nullptr);
}

// Removes its own owner from inside Deliver.
void RemoveOwnFromHandler(void* user, std::uint64_t, std::uint64_t, const void*, std::uint64_t) {
  auto* r = static_cast<Reentrant*>(user);
  r->removed = r->table->RemoveOwner(r->owner);
}

}  // namespace

// ---- The typed envelope codec (peer_message_rules.h) ----

TEST(TypedCodec, RoundTripKeepsEveryByteValue) {
  const std::string body = AllByteValues();
  const std::string bytes = pm::EncodeTyped(kTypeA, body);
  ASSERT_FALSE(bytes.empty());
  const pm::TypedDecoded d = pm::DecodeTyped(bytes.data(), bytes.size());
  EXPECT_EQ(d.refusal, pm::Refusal::kNone);
  EXPECT_EQ(d.type, kTypeA);
  EXPECT_EQ(d.body, body);
}

TEST(TypedCodec, EmptyBodyRoundTrips) {
  const std::string bytes = pm::EncodeTyped(kTypeB, std::string());
  ASSERT_FALSE(bytes.empty());
  const pm::TypedDecoded d = pm::DecodeTyped(bytes.data(), bytes.size());
  EXPECT_EQ(d.refusal, pm::Refusal::kNone);
  EXPECT_EQ(d.type, kTypeB);
  EXPECT_EQ(d.body.size(), kNoBytes);
}

TEST(TypedCodec, BoundIsExact) {
  // The worst-case type costs the same 11 bytes as any other (SymbolHash.value is fixed64), so one type proves the bound.
  const std::string atBound(pm::kMaxTypedBodyBytes, 'x');
  const std::string encoded = pm::EncodeTyped(kWorstCaseType, atBound);
  ASSERT_FALSE(encoded.empty());
  EXPECT_EQ(encoded.size(), pm::kMaxEnvelopeBytes);
  EXPECT_EQ(encoded.size() - atBound.size(), pm::kTypedEnvelopeOverheadBytes);
  EXPECT_EQ(pm::kMaxTypedBodyBytes, pm::kMaxEnvelopeBytes - pm::kTypedEnvelopeOverheadBytes);
  const pm::TypedDecoded d = pm::DecodeTyped(encoded.data(), encoded.size());
  EXPECT_EQ(d.refusal, pm::Refusal::kNone);
  EXPECT_EQ(d.type, kWorstCaseType);
  EXPECT_EQ(d.body.size(), pm::kMaxTypedBodyBytes);

  const std::string overBound(pm::kMaxTypedBodyBytes + kOneByte, 'x');
  EXPECT_TRUE(pm::EncodeTyped(kWorstCaseType, overBound).empty());
}

TEST(TypedCodec, BoundHoldsForBinaryBodies) {
  // The same bound with bytes that are not text: the length, not the content, decides.
  std::string atBound;
  while (atBound.size() < pm::kMaxTypedBodyBytes) atBound.push_back(static_cast<char>(kHighByte));
  const std::string encoded = pm::EncodeTyped(kTypeC, atBound);
  ASSERT_EQ(encoded.size(), pm::kMaxEnvelopeBytes);
  const pm::TypedDecoded d = pm::DecodeTyped(encoded.data(), encoded.size());
  EXPECT_EQ(d.refusal, pm::Refusal::kNone);
  EXPECT_EQ(d.body, atBound);
}

TEST(TypedCodec, EncodeRefusesTypeZero) {
  EXPECT_TRUE(pm::EncodeTyped(0, "x").empty());
}

TEST(TypedCodec, DecodeRefusesNullAndEmpty) {
  EXPECT_EQ(pm::DecodeTyped(nullptr, 0).refusal, pm::Refusal::kEmpty);
  EXPECT_EQ(pm::DecodeTyped(nullptr, kOneByte).refusal, pm::Refusal::kEmpty);
  const std::string none;
  EXPECT_EQ(pm::DecodeTyped(none.data(), kNoBytes).refusal, pm::Refusal::kEmpty);
}

TEST(TypedCodec, DecodeRefusesOversizeByOneByte) {
  const std::string big(pm::kMaxEnvelopeBytes + kOneByte, '\0');
  EXPECT_EQ(pm::DecodeTyped(big.data(), big.size()).refusal, pm::Refusal::kOversize);
}

TEST(TypedCodec, DecodeRefusesGarbage) {
  const std::string garbage(kGarbageBytes, static_cast<char>(kHighByte));
  EXPECT_EQ(pm::DecodeTyped(garbage.data(), garbage.size()).refusal, pm::Refusal::kUndecodable);
}

TEST(TypedCodec, DecodeRefusesAnotherEnvelopeArm) {
  gameservice::v1::Envelope envelope;
  envelope.mutable_lobby_session_event()->set_lobby_session_id("x");
  const std::string bytes = envelope.SerializeAsString();
  EXPECT_EQ(pm::DecodeTyped(bytes.data(), bytes.size()).refusal, pm::Refusal::kUnexpectedArm);
}

TEST(TypedCodec, DecodeReadsHostPingWithItsJsonBody) {
  // A host message decodes both ways: as a typed message its body is the JSON the host wrote, and Decode is unchanged.
  const std::string ping = pm::EncodePing(kPingSeq);
  const pm::TypedDecoded typed = pm::DecodeTyped(ping.data(), ping.size());
  EXPECT_EQ(typed.refusal, pm::Refusal::kNone);
  EXPECT_EQ(typed.type, pm::kPingType);
  EXPECT_EQ(typed.body, std::string(kPingBody));

  const pm::Decoded plain = pm::Decode(ping.data(), ping.size());
  EXPECT_EQ(plain.refusal, pm::Refusal::kNone);
  EXPECT_EQ(plain.message.kind, pm::Kind::kPing);
  EXPECT_EQ(plain.message.seq, kPingSeq);
}

TEST(TypedCodec, DecodeOfATypedPingIsUnchanged) {
  const std::string typed = pm::EncodeTyped(pm::kPingType, std::string(kPingBody));
  ASSERT_FALSE(typed.empty());
  const pm::Decoded plain = pm::Decode(typed.data(), typed.size());
  EXPECT_EQ(plain.refusal, pm::Refusal::kNone);
  EXPECT_EQ(plain.message.kind, pm::Kind::kPing);
  EXPECT_EQ(plain.message.seq, kPingSeq);

  const std::string reply = pm::EncodeTyped(pm::kPingType, "{\"seq\":9}");
  const pm::Decoded replyPlain = pm::Decode(reply.data(), reply.size());
  EXPECT_EQ(replyPlain.message.seq, kPingSeqReply);
}

// ---- The handler table (peer_dispatch_rules.h) ----

TEST(PeerDispatchRegister, FirstRegistrationIsOk) {
  pm::PeerDispatch table;
  EXPECT_EQ(table.Register(kOwnerA, kTypeA, &NoopHandler, nullptr), pm::RegisterResult::kOk);
  EXPECT_TRUE(table.Has(kTypeA));
  EXPECT_EQ(table.OwnerOf(kTypeA), std::string(kOwnerA));
  EXPECT_FALSE(table.Has(kTypeB));
  EXPECT_EQ(table.OwnerOf(kTypeB), std::string());
}

TEST(PeerDispatchRegister, RefusesEmptyOwner) {
  pm::PeerDispatch table;
  EXPECT_EQ(table.Register(std::string_view(), kTypeA, &NoopHandler, nullptr), pm::RegisterResult::kEmptyOwner);
  EXPECT_FALSE(table.Has(kTypeA));
}

TEST(PeerDispatchRegister, RefusesZeroType) {
  pm::PeerDispatch table;
  EXPECT_EQ(table.Register(kOwnerA, 0, &NoopHandler, nullptr), pm::RegisterResult::kZeroType);
}

TEST(PeerDispatchRegister, RefusesNullHandler) {
  pm::PeerDispatch table;
  EXPECT_EQ(table.Register(kOwnerA, kTypeA, nullptr, nullptr), pm::RegisterResult::kNullHandler);
  EXPECT_FALSE(table.Has(kTypeA));
}

TEST(PeerDispatchRegister, RefusesEachReservedHostType) {
  pm::PeerDispatch table;
  EXPECT_EQ(table.Register(kOwnerA, pm::kCapabilitiesType, &NoopHandler, nullptr), pm::RegisterResult::kReservedType);
  EXPECT_EQ(table.Register(kOwnerA, pm::kPingType, &NoopHandler, nullptr), pm::RegisterResult::kReservedType);
  EXPECT_EQ(table.Register(kOwnerA, pm::kPongType, &NoopHandler, nullptr), pm::RegisterResult::kReservedType);
  EXPECT_FALSE(table.Has(pm::kPingType));
}

TEST(PeerDispatchRegister, RefusesADuplicateOfAnyOwner) {
  pm::PeerDispatch table;
  ASSERT_EQ(table.Register(kOwnerA, kTypeA, &NoopHandler, nullptr), pm::RegisterResult::kOk);
  EXPECT_EQ(table.Register(kOwnerA, kTypeA, &NoopHandler, nullptr), pm::RegisterResult::kDuplicateType);
  EXPECT_EQ(table.Register(kOwnerB, kTypeA, &NoopHandler, nullptr), pm::RegisterResult::kDuplicateType);
  EXPECT_EQ(table.OwnerOf(kTypeA), std::string(kOwnerA));
}

TEST(PeerDispatchRegister, ChecksInTheDocumentedOrder) {
  pm::PeerDispatch table;
  // Every check fails at once: the empty owner is named first.
  EXPECT_EQ(table.Register(std::string_view(), 0, nullptr, nullptr), pm::RegisterResult::kEmptyOwner);
  // A zero type with a null handler: the type is named before the handler.
  EXPECT_EQ(table.Register(kOwnerA, 0, nullptr, nullptr), pm::RegisterResult::kZeroType);
  // A reserved type with a null handler: the handler is named before the reserved type.
  EXPECT_EQ(table.Register(kOwnerA, pm::kPingType, nullptr, nullptr), pm::RegisterResult::kNullHandler);
}

TEST(PeerDispatchRegister, ResultTokensAreWords) {
  EXPECT_STREQ(pm::RegisterResultName(pm::RegisterResult::kOk), "ok");
  EXPECT_STREQ(pm::RegisterResultName(pm::RegisterResult::kEmptyOwner), "empty_owner");
  EXPECT_STREQ(pm::RegisterResultName(pm::RegisterResult::kZeroType), "zero_type");
  EXPECT_STREQ(pm::RegisterResultName(pm::RegisterResult::kNullHandler), "null_handler");
  EXPECT_STREQ(pm::RegisterResultName(pm::RegisterResult::kReservedType), "reserved_type");
  EXPECT_STREQ(pm::RegisterResultName(pm::RegisterResult::kDuplicateType), "duplicate_type");
}

TEST(PeerDispatchRemove, RemovesOnlyThatOwnersHandlers) {
  pm::PeerDispatch table;
  ASSERT_EQ(table.Register(kOwnerA, kTypeA, &NoopHandler, nullptr), pm::RegisterResult::kOk);
  ASSERT_EQ(table.Register(kOwnerA, kTypeB, &NoopHandler, nullptr), pm::RegisterResult::kOk);
  ASSERT_EQ(table.Register(kOwnerB, kTypeC, &NoopHandler, nullptr), pm::RegisterResult::kOk);

  EXPECT_EQ(table.RemoveOwner(kOwnerA), kOwnerAHandlers);
  EXPECT_FALSE(table.Has(kTypeA));
  EXPECT_FALSE(table.Has(kTypeB));
  EXPECT_TRUE(table.Has(kTypeC));
  EXPECT_EQ(table.OwnerOf(kTypeC), std::string(kOwnerB));

  EXPECT_EQ(table.RemoveOwner(kOwnerA), kRemovedBySecondRemoval);
  EXPECT_EQ(table.RemoveOwner("nobody"), kRemovedBySecondRemoval);
}

TEST(PeerDispatchDeliver, PassesUserSenderTypeBodyAndSizeExactly) {
  pm::PeerDispatch table;
  Record rec;
  ASSERT_EQ(table.Register(kOwnerA, kTypeA, &RecordDelivery, &rec), pm::RegisterResult::kOk);

  const std::string body = AllByteValues();
  EXPECT_EQ(table.Deliver(kTypeA, kSenderPeer, body.data(), body.size()), pm::DeliverResult::kDelivered);
  EXPECT_TRUE(rec.called);
  EXPECT_EQ(rec.user, static_cast<void*>(&rec));
  EXPECT_EQ(rec.sender, kSenderPeer);
  EXPECT_EQ(rec.type, kTypeA);
  EXPECT_EQ(rec.size, body.size());
  EXPECT_EQ(rec.body, body);
}

TEST(PeerDispatchDeliver, NoHandlerForAnUnregisteredType) {
  pm::PeerDispatch table;
  Record rec;
  ASSERT_EQ(table.Register(kOwnerA, kTypeA, &RecordDelivery, &rec), pm::RegisterResult::kOk);
  EXPECT_EQ(table.Deliver(kTypeB, kOtherSenderPeer, nullptr, kNoBytes), pm::DeliverResult::kNoHandler);
  EXPECT_FALSE(rec.called);
}

TEST(PeerDispatchDeliver, HandlerRegistersAnotherTypeWithoutDeadlock) {
  pm::PeerDispatch table;
  Reentrant r{&table, kTypeB, pm::RegisterResult::kDuplicateType, 0, std::string()};
  ASSERT_EQ(table.Register(kOwnerA, kTypeA, &RegisterAnotherFromHandler, &r), pm::RegisterResult::kOk);
  EXPECT_EQ(table.Deliver(kTypeA, kSenderPeer, nullptr, kNoBytes), pm::DeliverResult::kDelivered);
  EXPECT_EQ(r.result, pm::RegisterResult::kOk);
  EXPECT_TRUE(table.Has(kTypeB));
}

TEST(PeerDispatchDeliver, HandlerRemovesItsOwnOwnerWithoutDeadlock) {
  pm::PeerDispatch table;
  Reentrant r{&table, 0, pm::RegisterResult::kOk, 0, kOwnerA};
  ASSERT_EQ(table.Register(kOwnerA, kTypeA, &RemoveOwnFromHandler, &r), pm::RegisterResult::kOk);
  EXPECT_EQ(table.Deliver(kTypeA, kSenderPeer, nullptr, kNoBytes), pm::DeliverResult::kDelivered);
  EXPECT_EQ(r.removed, kOwnerAHandlers - 1);
  EXPECT_FALSE(table.Has(kTypeA));
}

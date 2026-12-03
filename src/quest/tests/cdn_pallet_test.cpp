// Host test for pallets on the client (src/cdn/cdn_pallet.*; docs/adr/0055-pallets.md decision 5, docs/design/pallets.md sections 3
// and 7, P2 and P3): PlanPallets splits the items a run needs into pallets and the per-object list; PalletSplitter cuts a pallet's
// body into the objects it needs, with the checks a single object gets, and hands back every object it did not commit.
//
// Built and run by `just test-quest-data`.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "cdn/cdn_pallet.h"
#include "quest/tests/cdn_fake_env.h"
#include "quest/tests/test_check.h"

namespace {

namespace nc = nevr_cdn;
using cdn_test::FakeEnv;
using cdn_test::MakeFrame;
using cdn_test::Sha256Of;

constexpr std::uint64_t kBytesA = 300;
constexpr std::uint64_t kBytesB = 310;
constexpr std::uint64_t kBytesC = 320;
constexpr std::size_t kSizeA = 120;
constexpr std::size_t kSizeB = 127;
constexpr std::size_t kSizeC = 134;
constexpr std::uint64_t kOffset50 = 50;
constexpr std::uint64_t kOffset100 = 100;
constexpr std::uint64_t kPalletBytes = 1000;
constexpr std::size_t kCorruptAt = 60;  // a byte inside B's frame past its header
constexpr char kFlip = 0x01;
constexpr std::size_t kShortSize = 40;  // the store holds B's name at this size

// A store adapter in memory: what was committed, and how many bytes were written for each name (committed or not).
class MemStore : public nc::PrefetchStore {
 public:
  std::map<std::string, std::string> held;  // committed objects
  std::map<std::string, std::uint64_t> held_bytes;
  std::map<std::string, std::size_t> written;  // bytes written per name, aborted ones included
  std::size_t opens = 0;

  bool Has(const std::string& sha256) const override { return held.count(sha256) != 0; }
  bool HoldsSized(const std::string& sha256, std::uint64_t size, std::uint64_t bytes) const override {
    const auto it = held.find(sha256);
    return it != held.end() && it->second.size() == size && held_bytes.at(sha256) == bytes;
  }
  std::unique_ptr<nc::ObjectSink> Open(const std::string& sha256, std::uint64_t, nc::StoreStatus* status) override {
    ++opens;
    *status = nc::StoreStatus::kOk;
    return std::unique_ptr<nc::ObjectSink>(new Sink(this, sha256));
  }

 private:
  class Sink : public nc::ObjectSink {
   public:
    Sink(MemStore* store, std::string sha) : store_(store), sha_(std::move(sha)) {}
    nc::StoreStatus Write(const void* data, std::size_t length) override {
      pending_.append(static_cast<const char*>(data), length);
      store_->written[sha_] += length;
      return nc::StoreStatus::kOk;
    }
    nc::StoreStatus Commit() override {
      store_->held[sha_] = pending_;
      store_->held_bytes[sha_] = 0;
      return nc::StoreStatus::kOk;
    }
    void Abort() override { pending_.clear(); }

   private:
    MemStore* store_;
    std::string sha_;
    std::string pending_;
  };
};

struct Object {
  std::string frame;
  nc::Entry entry;
};

Object MakeObject(std::uint64_t bytes, std::size_t size, char fill, std::uint64_t offset) {
  Object o;
  o.frame = MakeFrame(bytes, size, fill);
  o.entry.label = "game";
  o.entry.sha256 = Sha256Of(o.frame);
  o.entry.size = o.frame.size();
  o.entry.bytes = bytes;
  o.entry.pallet = 0;
  o.entry.pallet_offset = offset;
  return o;
}

// A pallet of A, B and C end to end.
struct Pallet {
  Object a;
  Object b;
  Object c;
  std::string bytes;
  Pallet() {
    a = MakeObject(kBytesA, kSizeA, 'a', 0);
    b = MakeObject(kBytesB, kSizeB, 'b', kSizeA);
    c = MakeObject(kBytesC, kSizeC, 'c', kSizeA + kSizeB);
    bytes = a.frame + b.frame + c.frame;
  }
};

// Feeds `body` in chunks of `chunk` bytes; false when the splitter ended the transfer.
bool FeedAll(nc::PalletSplitter& s, const std::string& body, std::size_t chunk) {
  for (std::size_t at = 0; at < body.size(); at += chunk) {
    const std::size_t n = std::min(chunk, body.size() - at);
    if (!s.Feed(body.data() + at, n)) return false;
  }
  return true;
}

nc::PlanItem Item(const nc::Entry& e, bool cached = false) {
  nc::PlanItem item;
  item.entry = e;
  item.cached = cached;
  return item;
}

nc::Entry PlanEntry(char sha, std::uint32_t pallet, std::uint64_t offset) {
  nc::Entry e;
  e.sha256 = std::string(nc::kSha256HexChars, sha);
  e.size = 1;
  e.pallet = pallet;
  e.pallet_offset = offset;
  return e;
}

nc::Manifest TwoPallets() {
  nc::Manifest m;
  m.pallets.push_back({std::string(nc::kSha256HexChars, '0'), kPalletBytes});
  m.pallets.push_back({std::string(nc::kSha256HexChars, '1'), kPalletBytes});
  return m;
}

// ── P2: the plan ─────────────────────────────────────────────────────────────────────────────────────────────────────────────

void NeededEntriesOnTwoPalletsAndOneOffArePlannedInPlanOrder() {
  const nc::Manifest m = TwoPallets();
  const std::vector<nc::PlanItem> items = {Item(PlanEntry('a', 1, kOffset100)), Item(PlanEntry('b', 0, kOffset50)),
                                           Item(PlanEntry('c', nc::kNoPallet, 0)), Item(PlanEntry('d', 0, 0)),
                                           Item(PlanEntry('e', 1, 0))};
  const nc::PalletPlan plan = nc::PlanPallets(items, m, {});
  QCHECK(plan.pallets.size() == 2);
  if (plan.pallets.size() != 2) return;
  // Pallet 1 first: its first needed entry is the plan's first item.
  QCHECK(plan.pallets[0].sha256 == m.pallets[1].sha256 && plan.pallets[0].size == kPalletBytes);
  QCHECK(plan.pallets[0].needed.size() == 2 && plan.pallets[0].needed[0].sha256[0] == 'e' && plan.pallets[0].needed[1].sha256[0] == 'a');
  QCHECK(plan.pallets[1].sha256 == m.pallets[0].sha256);
  QCHECK(plan.pallets[1].needed.size() == 2 && plan.pallets[1].needed[0].sha256[0] == 'd' && plan.pallets[1].needed[1].sha256[0] == 'b');
  QCHECK(plan.per_object.size() == 1 && plan.per_object[0].sha256[0] == 'c');
}

void ACachedEntryAndOneAlreadyFetchedAreInNoList() {
  const nc::Manifest m = TwoPallets();
  const std::vector<nc::PlanItem> items = {Item(PlanEntry('a', 0, 0), true), Item(PlanEntry('b', 0, kOffset50)),
                                           Item(PlanEntry('c', nc::kNoPallet, 0), true), Item(PlanEntry('d', nc::kNoPallet, 0))};
  const std::set<std::string> done = {std::string(nc::kSha256HexChars, 'b'), std::string(nc::kSha256HexChars, 'd')};
  const nc::PalletPlan plan = nc::PlanPallets(items, m, done);
  QCHECK(plan.pallets.empty() && plan.per_object.empty());
}

void TwoEntriesWithOneSha256ArePlannedOnce() {
  const nc::Manifest m = TwoPallets();
  nc::Entry twin = PlanEntry('a', 0, 0);
  twin.label = "other";
  const std::vector<nc::PlanItem> items = {Item(PlanEntry('a', 0, 0)), Item(twin), Item(PlanEntry('c', nc::kNoPallet, 0)),
                                           Item(PlanEntry('c', nc::kNoPallet, 0))};
  const nc::PalletPlan plan = nc::PlanPallets(items, m, {});
  QCHECK(plan.pallets.size() == 1 && plan.pallets[0].needed.size() == 1);
  QCHECK(plan.per_object.size() == 1);
}

// ── P3: the splitter ─────────────────────────────────────────────────────────────────────────────────────────────────────────

void APalletInOneChunkOrOneByteAtATimeCommitsEveryNeededObject() {
  const std::size_t chunks[] = {Pallet().bytes.size(), 1};
  for (const std::size_t chunk : chunks) {
    Pallet p;
    FakeEnv env;
    MemStore store;
    std::vector<std::string> said;
    nc::PalletSplitter s(env, store, p.bytes.size(), {p.a.entry, p.c.entry}, [&said](const nc::Entry& e) { said.push_back(e.sha256); });
    QCHECK(FeedAll(s, p.bytes, chunk));
    s.Finish();
    QCHECK(store.held.size() == 2 && store.held[p.a.entry.sha256] == p.a.frame && store.held[p.c.entry.sha256] == p.c.frame);
    QCHECK(s.returned().empty() && s.committed().size() == 2 && s.failed() == 0);
    QCHECK(said.size() == 2 && s.bytes_stored() == kSizeA + kSizeC && s.position() == p.bytes.size());
    // B is not needed: none of its bytes were written.
    QCHECK(store.written.count(p.b.entry.sha256) == 0 && store.opens == 2);
  }
}

void AnObjectHeldAtItsSizeIsReadPastAndOneHeldAtAnotherSizeIsReturned() {
  Pallet p;
  FakeEnv env;
  MemStore store;
  store.held[p.a.entry.sha256] = p.a.frame;  // A at its size
  store.held_bytes[p.a.entry.sha256] = kBytesA;
  store.held[p.b.entry.sha256] = std::string(kShortSize, 'x');  // B under its name at another size
  store.held_bytes[p.b.entry.sha256] = kBytesB;
  nc::PalletSplitter s(env, store, p.bytes.size(), {p.a.entry, p.b.entry, p.c.entry});
  QCHECK(FeedAll(s, p.bytes, p.bytes.size()));
  s.Finish();
  QCHECK(store.opens == 1 && store.written.count(p.a.entry.sha256) == 0 && store.written.count(p.b.entry.sha256) == 0);
  QCHECK(s.held() == 1 && s.committed().size() == 1 && s.committed()[0].sha256 == p.c.entry.sha256);
  QCHECK(s.returned().size() == 1 && s.returned()[0].sha256 == p.b.entry.sha256);
}

void ACorruptedByteAbortsThatObjectAndTheNextOneCommits() {
  Pallet p;
  std::string body = p.bytes;
  body[kSizeA + kCorruptAt] = static_cast<char>(body[kSizeA + kCorruptAt] ^ kFlip);
  FakeEnv env;
  MemStore store;
  nc::PalletSplitter s(env, store, body.size(), {p.a.entry, p.b.entry, p.c.entry});
  QCHECK(FeedAll(s, body, 1));
  s.Finish();
  QCHECK(store.held.count(p.b.entry.sha256) == 0 && store.held.count(p.a.entry.sha256) == 1 && store.held.count(p.c.entry.sha256) == 1);
  QCHECK(s.failed() == 1 && s.returned().size() == 1 && s.returned()[0].sha256 == p.b.entry.sha256);
}

void ABodyThatEndsEarlyReturnsTheRestAndOneTooLongEndsTheTransfer() {
  Pallet p;
  {
    FakeEnv env;
    MemStore store;
    nc::PalletSplitter s(env, store, p.bytes.size(), {p.a.entry, p.b.entry, p.c.entry});
    QCHECK(FeedAll(s, p.bytes.substr(0, kSizeA + kSizeB / 2), 1));
    s.Finish();
    QCHECK(store.held.size() == 1 && store.held.count(p.a.entry.sha256) == 1);
    QCHECK(s.returned().size() == 2 && s.returned()[0].sha256 == p.b.entry.sha256 && s.returned()[1].sha256 == p.c.entry.sha256);
  }
  {
    FakeEnv env;
    MemStore store;
    nc::PalletSplitter s(env, store, p.bytes.size(), {p.a.entry, p.b.entry, p.c.entry});
    QCHECK(!FeedAll(s, p.bytes + "extra", p.bytes.size() + 1));
    s.Finish();
    QCHECK(s.too_long() && s.position() == p.bytes.size());
    QCHECK(store.held.size() == 3 && s.returned().empty());  // the bytes up to the pallet's size were still split
  }
}

void AFrameHeaderThatDisagreesWithItsEntryHasNoByteWritten() {
  Pallet p;
  nc::Entry wrong = p.b.entry;
  wrong.bytes = kBytesB + 1;  // the header states kBytesB
  FakeEnv env;
  MemStore store;
  nc::PalletSplitter s(env, store, p.bytes.size(), {p.a.entry, wrong, p.c.entry});
  QCHECK(FeedAll(s, p.bytes, 1));
  s.Finish();
  QCHECK(store.written.count(wrong.sha256) == 0 && store.held.count(wrong.sha256) == 0);
  QCHECK(s.returned().size() == 1 && s.returned()[0].sha256 == wrong.sha256 && store.held.size() == 2);
}

// The splitter keeps every object the pallet verifies and reports only the wanted ones: an unwanted object that verifies is committed
// (on_commit is called, the store holds it) but is not in committed(); an unwanted object that fails its check counts nothing and is
// not handed back.
void AnUnwantedObjectThatVerifiesIsKeptAndOneThatFailsIsNotCounted() {
  Pallet p;
  std::string body = p.bytes;
  body[kSizeA + kCorruptAt] = static_cast<char>(body[kSizeA + kCorruptAt] ^ kFlip);  // b fails; a and c verify
  FakeEnv env;
  MemStore store;
  std::vector<std::string> said;
  nc::PalletSplitter s(env, store, body.size(), {p.a.entry, p.b.entry, p.c.entry}, std::set<std::string>{p.a.entry.sha256},
                       [&said](const nc::Entry& e) { said.push_back(e.sha256); });
  QCHECK(FeedAll(s, body, 1));
  s.Finish();
  QCHECK(store.held.count(p.a.entry.sha256) == 1 && store.held.count(p.c.entry.sha256) == 1 && store.held.count(p.b.entry.sha256) == 0);
  QCHECK(said.size() == 2 && said[0] == p.a.entry.sha256 && said[1] == p.c.entry.sha256);
  QCHECK(s.committed().size() == 1 && s.committed()[0].sha256 == p.a.entry.sha256);
  QCHECK(s.failed() == 0 && s.returned().empty());
}

// An unwanted entry is neither held, returned nor counted: one the store holds at its size is read past (held() does not count it), one
// the body ends before is not handed back, and one behind the reader (an overlap the manifest reader would have refused) is not either.
void AnUnwantedEntryIsNotHeldReturnedOrCountedWhenTheBodyEndsOrOverlaps() {
  Pallet p;
  FakeEnv env;
  {
    MemStore store;
    store.held[p.b.entry.sha256] = std::string(p.b.entry.size, 'x');
    store.held_bytes[p.b.entry.sha256] = p.b.entry.bytes;
    nc::PalletSplitter s(env, store, p.bytes.size(), {p.a.entry, p.b.entry, p.c.entry}, std::set<std::string>{p.a.entry.sha256}, nullptr);
    QCHECK(FeedAll(s, p.bytes, p.bytes.size()));
    s.Finish();
    QCHECK(s.held() == 0 && s.returned().empty());
  }
  {
    MemStore store;
    nc::PalletSplitter s(env, store, p.a.frame.size(), {p.a.entry, p.b.entry, p.c.entry}, std::set<std::string>{p.a.entry.sha256}, nullptr);
    QCHECK(FeedAll(s, p.a.frame, 1));
    s.Finish();
    QCHECK(s.returned().empty() && s.failed() == 0);
  }
  {
    nc::Entry overlap = p.b.entry;
    overlap.pallet_offset = 0;
    MemStore store;
    nc::PalletSplitter s(env, store, p.bytes.size(), {p.a.entry, overlap}, std::set<std::string>{p.a.entry.sha256}, nullptr);
    QCHECK(FeedAll(s, p.bytes, 1));
    s.Finish();
    QCHECK(s.returned().empty());
  }
}

}  // namespace

int main() {
  AnUnwantedEntryIsNotHeldReturnedOrCountedWhenTheBodyEndsOrOverlaps();
  AnUnwantedObjectThatVerifiesIsKeptAndOneThatFailsIsNotCounted();
  NeededEntriesOnTwoPalletsAndOneOffArePlannedInPlanOrder();
  ACachedEntryAndOneAlreadyFetchedAreInNoList();
  TwoEntriesWithOneSha256ArePlannedOnce();
  APalletInOneChunkOrOneByteAtATimeCommitsEveryNeededObject();
  AnObjectHeldAtItsSizeIsReadPastAndOneHeldAtAnotherSizeIsReturned();
  ACorruptedByteAbortsThatObjectAndTheNextOneCommits();
  ABodyThatEndsEarlyReturnsTheRestAndOneTooLongEndsTheTransfer();
  AFrameHeaderThatDisagreesWithItsEntryHasNoByteWritten();
  if (quest_test::Failures() != 0) {
    std::fprintf(stderr, "cdn_pallet_test: %d check(s) failed\n", quest_test::Failures());
    return 1;
  }
  std::printf("cdn_pallet_test: all checks passed\n");
  return 0;
}

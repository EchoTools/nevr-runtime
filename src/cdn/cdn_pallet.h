/* Pallets on the client (docs/adr/0055-pallets.md decision 5, docs/design/pallets.md section 3): a pallet is one immutable file of
 * whole zstd frames end to end, served at blobs/sha256/<pallet sha256>; the manifest says where each object lies on one
 * (cdn_manifest.h). The first build fetches a pallet whole and cuts it into objects as it streams in. Shared by PC and Quest.
 *
 *   PlanPallets    (pure) which pallets a run fetches, each with the objects it needs from it and every object the manifest places on
 *                  it, and which objects go per object.
 *   PalletSplitter (streaming) one per pallet GET: writes each object the pallet places (the needed ones and the rest) through the
 *                  first-run prefetch's store adapter (PrefetchStore, cdn_prefetch.h) with the same checks a single object gets (frame
 *                  header against the entry, size, SHA-256), reads past every other byte, and hands back each needed object it did not
 *                  commit, so the run fetches that one per object.
 *
 * The cache never holds a pallet, only objects. Nothing here makes a request, writes an event or decides an outcome: the run
 * (FetchAndMount, cdn_run.cpp) does, and an object's outcome (stored, failed, undeliverable) is decided only by the per-object path.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "cdn/cdn_env.h"
#include "cdn/cdn_format.h"
#include "cdn/cdn_manifest.h"
#include "cdn/cdn_plan.h"
#include "cdn/cdn_prefetch.h"

namespace nevr_cdn {

// One pallet a run fetches: its name, its size, the entries it needs from it (ordered by pallet_offset), and every entry the manifest
// places on it (ordered by pallet_offset, one per sha256, the needed ones among them). The splitter keeps each verified object of the
// pallet, whichever pass asked for it (docs/adr/0055-pallets.md decision 5).
struct PalletJob {
  std::string sha256;
  std::uint64_t size = 0;
  std::vector<Entry> needed;
  std::vector<Entry> entries;
};

struct PalletPlan {
  std::vector<PalletJob> pallets;  // ordered by the plan position of each pallet's first needed entry
  std::vector<Entry> per_object;   // the needed entries on no pallet, in plan order
};

// The items a run would fetch today (not cached, not in `done`: already fetched or failed in this run), in plan order, each sha256
// once, split into pallets and the per-object list (docs/design/pallets.md section 3, PlanPallets).
PalletPlan PlanPallets(const std::vector<PlanItem>& items, const Manifest& manifest, const std::set<std::string>& done);

// Cuts one pallet's body into the objects it places (docs/design/pallets.md section 3, PalletSplitter). Feed it each body chunk as
// it arrives, then Finish it once when the transfer ends, however it ended.
class PalletSplitter {
 public:
  // Every entry is needed: the entries are the needed ones.
  // `on_commit`, when set, is called once for each object committed, after its Commit. A store that stages commits (cdn_prefetch.h
  // PrefetchStore::Flush) holds the object only after its next Flush, which is the caller's.
  PalletSplitter(Env& env, PrefetchStore& store, std::uint64_t pallet_size, std::vector<Entry> needed,
                 std::function<void(const Entry&)> on_commit = nullptr);
  // `entries` are cut in pallet order, and each one that verifies is committed (on_commit is called for it); `wanted` is the sha256 set
  // the run needs from them. Only a wanted entry counts toward held, failed and returned: an entry the run does not want is kept when
  // it verifies and read past when it does not.
  PalletSplitter(Env& env, PrefetchStore& store, std::uint64_t pallet_size, std::vector<Entry> entries, const std::set<std::string>& wanted,
                 std::function<void(const Entry&)> on_commit);
  ~PalletSplitter();
  PalletSplitter(const PalletSplitter&) = delete;
  PalletSplitter& operator=(const PalletSplitter&) = delete;

  // The next body bytes. False ends the transfer: the body passed the pallet's size (too_long). A byte past the size is never read.
  bool Feed(const void* data, std::size_t length);
  // The transfer ended: an object still being written is aborted, and every wanted object not committed is handed back.
  void Finish();

  // Each wanted entry not committed (never reached, failed its check, or held at another size), in pallet order. Valid after Finish.
  const std::vector<Entry>& returned() const { return returned_; }
  // Each wanted entry committed by this pallet.
  const std::vector<Entry>& committed() const { return committed_; }
  bool too_long() const { return too_long_; }
  std::uint64_t position() const { return pos_; }  // body bytes read so far: the pallet's bytes downloaded
  std::size_t held() const { return held_; }      // wanted objects the store holds at the entry's size, read past
  std::size_t failed() const { return failed_; }  // wanted objects aborted by a check or by the store
  std::uint64_t bytes_stored() const { return bytes_stored_; }  // every object committed, wanted or not

 private:
  enum class Mode { kNone, kWrite, kSkip };
  void Begin(const Entry& e);
  void Take(const unsigned char* data, std::size_t length);
  void End();
  void Fail();
  bool Wanted(const Entry& e) const { return wanted_.count(e.sha256) != 0; }

  Env& env_;
  PrefetchStore& store_;
  std::uint64_t size_;
  std::vector<Entry> entries_;
  std::set<std::string> wanted_;
  std::function<void(const Entry&)> on_commit_;
  std::uint64_t pos_ = 0;
  std::size_t next_ = 0;  // the entry the next object starts
  Mode mode_ = Mode::kNone;
  std::uint64_t end_ = 0;  // the pallet offset the current object ends at
  bool returned_current_ = false;  // the current object is to be handed back when it ends (if wanted)
  std::unique_ptr<ObjectSink> sink_;
  std::unique_ptr<Hasher> hasher_;
  unsigned char head_[kMaxFrameHeaderBytes] = {};
  std::size_t head_needed_ = 0;
  std::size_t head_have_ = 0;
  bool head_checked_ = false;
  bool too_long_ = false;
  bool finished_ = false;
  std::size_t held_ = 0;
  std::size_t failed_ = 0;
  std::uint64_t bytes_stored_ = 0;
  std::vector<Entry> returned_;
  std::vector<Entry> committed_;
};

}  // namespace nevr_cdn

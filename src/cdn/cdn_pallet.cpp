// Pallets on the client: the plan and the splitter (cdn_pallet.h).
#include "cdn/cdn_pallet.h"

#include <algorithm>
#include <map>
#include <utility>

#include "cdn/cdn_validate.h"

namespace nevr_cdn {

namespace {

// The sha256 of each entry: the wanted set of a splitter whose entries are all needed.
std::set<std::string> ShasOf(const std::vector<Entry>& entries) {
  std::set<std::string> shas;
  for (const Entry& e : entries) shas.insert(e.sha256);
  return shas;
}

}  // namespace

PalletPlan PlanPallets(const std::vector<PlanItem>& items, const Manifest& manifest, const std::set<std::string>& done) {
  PalletPlan plan;
  std::set<std::string> seen;
  std::map<std::uint32_t, std::size_t> slot;  // a pallet's index in the manifest -> its place in plan.pallets
  for (const PlanItem& item : items) {
    const Entry& e = item.entry;
    if (item.cached || done.count(e.sha256) != 0 || !seen.insert(e.sha256).second) continue;
    if (e.pallet == kNoPallet || e.pallet >= manifest.pallets.size()) {
      plan.per_object.push_back(e);
      continue;
    }
    const auto found = slot.find(e.pallet);
    if (found == slot.end()) {
      slot[e.pallet] = plan.pallets.size();
      PalletJob job;
      job.sha256 = manifest.pallets[e.pallet].sha256;
      job.size = manifest.pallets[e.pallet].size;
      job.needed.push_back(e);
      plan.pallets.push_back(std::move(job));
    } else {
      plan.pallets[found->second].needed.push_back(e);
    }
  }
  for (PalletJob& job : plan.pallets) {
    std::stable_sort(job.needed.begin(), job.needed.end(),
                     [](const Entry& a, const Entry& b) { return a.pallet_offset < b.pallet_offset; });
  }
  // Every manifest entry placed on a pallet the run fetches joins that pallet's entries, so the splitter keeps each verified one,
  // whichever pass asked for it (docs/adr/0055-pallets.md decision 5). One entry per sha256; the needed ones are among them.
  for (const Entry& e : manifest.entries) {
    if (e.pallet == kNoPallet) continue;
    const auto found = slot.find(e.pallet);
    if (found != slot.end()) plan.pallets[found->second].entries.push_back(e);
  }
  for (PalletJob& job : plan.pallets) {
    job.entries.insert(job.entries.end(), job.needed.begin(), job.needed.end());
    std::stable_sort(job.entries.begin(), job.entries.end(),
                     [](const Entry& a, const Entry& b) { return a.pallet_offset < b.pallet_offset; });
    std::vector<Entry> kept;
    std::set<std::string> placed;
    for (const Entry& e : job.entries) {
      if (placed.insert(e.sha256).second) kept.push_back(e);
    }
    job.entries = std::move(kept);
  }
  return plan;
}

PalletSplitter::PalletSplitter(Env& env, PrefetchStore& store, std::uint64_t pallet_size, std::vector<Entry> needed,
                               std::function<void(const Entry&)> on_commit)
    : PalletSplitter(env, store, pallet_size, needed, ShasOf(needed), std::move(on_commit)) {}

PalletSplitter::PalletSplitter(Env& env, PrefetchStore& store, std::uint64_t pallet_size, std::vector<Entry> entries,
                               const std::set<std::string>& wanted, std::function<void(const Entry&)> on_commit)
    : env_(env), store_(store), size_(pallet_size), entries_(std::move(entries)), wanted_(wanted), on_commit_(std::move(on_commit)) {}

PalletSplitter::~PalletSplitter() { Finish(); }

// The object `e` starts at the current byte: read past it when the store holds it (at the entry's size, or at another, which is
// handed back so the per-object path refuses it by name), else open its sink.
void PalletSplitter::Begin(const Entry& e) {
  end_ = e.pallet_offset + e.size;
  returned_current_ = false;
  if (store_.Has(e.sha256)) {
    mode_ = Mode::kSkip;
    if (store_.HoldsSized(e.sha256, e.size, e.bytes)) {
      if (Wanted(e)) ++held_;
    } else {
      returned_current_ = true;
    }
    return;
  }
  StoreStatus status = StoreStatus::kOk;
  sink_ = store_.Open(e.sha256, e.size, &status);
  hasher_ = env_.NewHasher();
  if (!sink_ || !hasher_) {
    sink_.reset();
    Fail();
    return;
  }
  mode_ = Mode::kWrite;
  head_needed_ = static_cast<std::size_t>(std::min<std::uint64_t>(kMaxFrameHeaderBytes, e.size));
  head_have_ = 0;
  head_checked_ = false;
}

// The current object failed a check or the store refused it: nothing of it stays, and the rest of its bytes are read past.
void PalletSplitter::Fail() {
  if (sink_) sink_->Abort();
  sink_.reset();
  if (Wanted(entries_[next_])) ++failed_;
  returned_current_ = true;
  mode_ = Mode::kSkip;
}

// `length` bytes of the current object. The header is held back until it is whole and checked, so a frame that disagrees with its
// entry has no byte written.
void PalletSplitter::Take(const unsigned char* data, std::size_t length) {
  if (mode_ != Mode::kWrite) return;
  const Entry& e = entries_[next_];
  hasher_->Update(data, length);
  if (!head_checked_) {
    const std::size_t take = std::min(length, head_needed_ - head_have_);
    std::copy_n(data, take, head_ + head_have_);
    head_have_ += take;
    data += take;
    length -= take;
    if (head_have_ < head_needed_) return;
    head_checked_ = true;
    if (CheckFrame(head_, head_have_, e.size, e.bytes) != Rule::kNone || sink_->Write(head_, head_have_) != StoreStatus::kOk) {
      Fail();
      return;
    }
  }
  if (length != 0 && sink_->Write(data, length) != StoreStatus::kOk) Fail();
}

// The current object's last byte has been read: its digest must be the entry's, then it is committed.
void PalletSplitter::End() {
  const Entry& e = entries_[next_];
  if (mode_ == Mode::kWrite) {
    // Every byte of the object has been read, so its header is whole and was checked, except for an object of 0 bytes, which has none.
    if (!head_checked_ && CheckFrame(head_, head_have_, e.size, e.bytes) != Rule::kNone) {
      Fail();
    } else if (hasher_->Hex() != e.sha256 || sink_->Commit() != StoreStatus::kOk) {
      Fail();
    } else {
      sink_.reset();
      if (Wanted(e)) committed_.push_back(e);
      bytes_stored_ += e.size;
      if (on_commit_) on_commit_(e);
    }
  }
  if (returned_current_ && Wanted(e)) returned_.push_back(e);
  mode_ = Mode::kNone;
  ++next_;
}

bool PalletSplitter::Feed(const void* data, std::size_t length) {
  if (finished_ || too_long_) return false;
  const unsigned char* bytes = static_cast<const unsigned char*>(data);
  if (length > size_ - pos_) {
    too_long_ = true;
    length = static_cast<std::size_t>(size_ - pos_);  // the bytes up to the pallet's size are still read
  }
  while (true) {
    // An object that starts (or is empty and ends) at this byte.
    while (mode_ == Mode::kNone && next_ < entries_.size() && entries_[next_].pallet_offset <= pos_) {
      if (entries_[next_].pallet_offset < pos_) {  // behind the reader: never on an overlap-free plan, handed back
        if (Wanted(entries_[next_])) returned_.push_back(entries_[next_]);
        ++next_;
        continue;
      }
      Begin(entries_[next_]);
      if (end_ == pos_) End();
    }
    if (length == 0) break;
    std::size_t n = length;
    if (mode_ == Mode::kNone) {
      if (next_ < entries_.size()) n = static_cast<std::size_t>(std::min<std::uint64_t>(length, entries_[next_].pallet_offset - pos_));
    } else {
      n = static_cast<std::size_t>(std::min<std::uint64_t>(length, end_ - pos_));
      Take(bytes, n);
    }
    bytes += n;
    length -= n;
    pos_ += n;
    if (mode_ != Mode::kNone && pos_ == end_) End();
  }
  return !too_long_;
}

void PalletSplitter::Finish() {
  if (finished_) return;
  finished_ = true;
  if (mode_ != Mode::kNone) {  // the body ended inside this object
    const Entry& e = entries_[next_];
    if (sink_) sink_->Abort();
    sink_.reset();
    if (mode_ == Mode::kWrite && Wanted(e)) ++failed_;
    if ((mode_ == Mode::kWrite || returned_current_) && Wanted(e)) returned_.push_back(e);
    mode_ = Mode::kNone;
    ++next_;
  }
  for (; next_ < entries_.size(); ++next_) {
    if (Wanted(entries_[next_])) returned_.push_back(entries_[next_]);
  }
}

}  // namespace nevr_cdn

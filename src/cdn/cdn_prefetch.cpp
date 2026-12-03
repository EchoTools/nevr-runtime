// The first-run prefetch: each object is fetched through a GET, verified against its SHA-256 and committed to the store (cdn_prefetch.h).
#include "cdn/cdn_prefetch.h"

#include <set>
#include <utility>

#include "cdn/cdn_format.h"
#include "cdn/cdn_store.h"

namespace nevr_cdn {

namespace {

const char* ReasonOf(PrefetchStatus status) noexcept {
  switch (status) {
    case PrefetchStatus::kComplete: return "complete";
    case PrefetchStatus::kHttpFailed: return "http_status";
    case PrefetchStatus::kTransport: return "transport";
    case PrefetchStatus::kStalled: return "stalled";
    case PrefetchStatus::kHeldWrongSize: return "held_size_mismatch";
    case PrefetchStatus::kHashMismatch: return "sha256_mismatch";
    case PrefetchStatus::kSizeMismatch: return "size_mismatch";
    case PrefetchStatus::kNoSpace: return "no_space";
    case PrefetchStatus::kStoreFailed: return "store_failed";
    case PrefetchStatus::kCancelled: return "cancelled";
  }
  return "unknown";
}

bool IsRefusal(PrefetchStatus status) noexcept {
  return status == PrefetchStatus::kHashMismatch || status == PrefetchStatus::kSizeMismatch ||
         status == PrefetchStatus::kHeldWrongSize;
}

// The outcome of one object's transfer.
struct Attempt {
  PrefetchStatus status = PrefetchStatus::kComplete;
  std::string detail;        // the failing step's own words: a status code, a store status, a transport code
  long http_status = 0;      // the answer's status, when one was received
  std::string actual_sha256; // the body's digest, for a hash mismatch
};

// What a transfer ended with: the first status it was handed, the stops its callbacks set, the bytes it delivered and their digest.
struct Ended {
  long answer = 0;
  bool stalled = false;
  bool cancelled = false;
  bool too_long = false;
  std::uint64_t delivered = 0;
  std::string digest;
  HttpResult http;
};

// The checks on a transfer's end, in the order the run has always made them: the first one that fails names the object's status. An object
// that passes them is ready to be committed.
Attempt Judge(const Entry& entry, std::uint64_t stall_ms, const Ended& e) {
  Attempt out;
  if (e.answer != 0 && e.answer != kHttpOk && e.answer != kHttpPartialContent) {
    out.status = PrefetchStatus::kHttpFailed;
    out.http_status = e.answer;
    out.detail = std::to_string(e.answer);
    return out;
  }
  if (e.stalled) {
    out.status = PrefetchStatus::kStalled;
    out.detail = "no bytes for " + std::to_string(stall_ms) + " ms";
    return out;
  }
  if (e.cancelled) {
    out.status = PrefetchStatus::kCancelled;
    out.detail = "cancelled";
    return out;
  }
  if (e.too_long) {
    out.status = PrefetchStatus::kSizeMismatch;
    out.detail = "longer than the manifest's size";
    return out;
  }
  if (!e.http.completed) {
    out.status = PrefetchStatus::kTransport;
    out.http_status = e.http.status;
    out.detail = "code " + std::to_string(e.http.code);
    return out;
  }
  if (e.delivered != entry.size) {
    out.status = PrefetchStatus::kSizeMismatch;
    out.detail = "shorter than the manifest's size";
    return out;
  }
  if (e.digest != entry.sha256) {
    out.status = PrefetchStatus::kHashMismatch;
    out.actual_sha256 = e.digest;
    out.detail = "sha256 differs from the manifest";
    return out;
  }
  out.status = PrefetchStatus::kComplete;
  return out;
}

// The attempt a store status ends an object with: no room is kNoSpace, anything else a store failure, named by the store's own word.
Attempt StoreFailure(StoreStatus status) {
  Attempt out;
  out.status = status == StoreStatus::kNoSpace ? PrefetchStatus::kNoSpace : PrefetchStatus::kStoreFailed;
  out.detail = StoreStatusName(status);
  return out;
}

// Commits a verified object's sink. The store's refusal ends the object.
Attempt Commit(ObjectSink& sink) {
  const StoreStatus commit = sink.Commit();
  if (commit != StoreStatus::kOk) return StoreFailure(commit);
  return Attempt();
}

// Streams one object from the transport into a sink, verifies it and commits it. `on_bytes` is called with each chunk stored. This is the
// path of an Env that makes one GET at a time.
Attempt Transfer(Env& env, PrefetchStore& store, const PrefetchConfig& config, const Entry& entry,
                 const std::function<void(std::uint64_t)>& on_bytes) {
  StoreStatus open_status = StoreStatus::kOk;
  std::unique_ptr<ObjectSink> sink = store.Open(entry.sha256, entry.size, &open_status);
  if (!sink) return StoreFailure(open_status);

  std::unique_ptr<Hasher> hasher = env.NewHasher();
  Ended e;
  StoreStatus write_status = StoreStatus::kOk;
  std::uint64_t last_byte_ms = env.NowMs();

  const std::string url = config.base_url + "blobs/sha256/" + entry.sha256;
  const HttpBody on_body = [&](long status, const void* data, std::size_t length) -> bool {
    if (e.answer == 0) e.answer = status;
    if (status != kHttpOk && status != kHttpPartialContent) return false;  // a refused answer delivers nothing
    if (length == 0) return true;
    if (e.delivered + length > entry.size) {
      e.too_long = true;
      return false;
    }
    hasher->Update(data, length);
    write_status = sink->Write(data, length);
    if (write_status != StoreStatus::kOk) return false;
    e.delivered += length;
    last_byte_ms = env.NowMs();
    on_bytes(length);
    return true;
  };
  const std::function<bool()> keep_going = [&]() -> bool {
    if (env.NowMs() - last_byte_ms >= config.stall_ms) {
      e.stalled = true;
      return false;
    }
    if (config.keep_going && !config.keep_going()) {
      e.cancelled = true;
      return false;
    }
    return true;
  };

  e.http = env.Get(url, on_body, keep_going);

  // A write the store refused ends the object first, as it always has; the sink gives its bytes back.
  if (write_status != StoreStatus::kOk) {
    sink->Abort();
    return StoreFailure(write_status);
  }
  e.digest = hasher->Hex();
  Attempt out = Judge(entry, config.stall_ms, e);
  if (out.status != PrefetchStatus::kComplete) {
    sink->Abort();
    return out;
  }
  return Commit(*sink);
}

// Opens the store's sink for a verified body, writes it and commits it. The store takes one writer at a time, so the run calls this for one
// object at a time.
Attempt StoreBody(PrefetchStore& store, const Entry& entry, const std::string& body) {
  StoreStatus open_status = StoreStatus::kOk;
  std::unique_ptr<ObjectSink> sink = store.Open(entry.sha256, entry.size, &open_status);
  if (!sink) return StoreFailure(open_status);
  const StoreStatus write = sink->Write(body.data(), body.size());
  if (write != StoreStatus::kOk) {
    sink->Abort();
    return StoreFailure(write);
  }
  return Commit(*sink);
}

// One run: the objects, what they have produced, and the events. The transports (one GET at a time, or several at once) both run through it.
class FetchRun {
 public:
  FetchRun(Env& env, PrefetchStore& store, const PrefetchConfig& config, std::vector<Entry> objects, std::uint64_t total)
      : env_(env), store_(store), config_(config), objects_(std::move(objects)), total_(total) {
    result_.objects = objects_.size();
  }

  // Makes one GET at a time, streaming each body into its sink as it arrives.
  void RunSerial() {
    for (const Entry& entry : objects_) {
      const Lookup look = LookUp(entry);
      if (look == Lookup::kRefused) return;
      if (look == Lookup::kHeld) continue;
      std::uint64_t stored_now = 0;
      Attempt attempt = Transfer(env_, store_, config_, entry, [&](std::uint64_t n) {
        stored_now += n;
        done_ += n;
        Report();
      });
      if (attempt.status != PrefetchStatus::kComplete) {
        Fail(entry, attempt);
        return;
      }
      if (!Committed(entry, stored_now)) return;
    }
  }

  // The last batch of a run is held before the run reports, however its transfers ended. A run that already failed flushed its own batch.
  void EndRun() {
    if (!pending_.empty()) FlushOrEnd();
  }

  // Keeps up to kPrefetchWindow GETs in flight on `gets`, within the byte budget. A body is held in its flight until the transfer ends;
  // then it is verified and committed, one object at a time. The first object that cannot be had ends the run; the GETs still in flight are
  // ended with `gets` and their bytes are never stored.
  void RunConcurrent(ConcurrentGets& gets) {
    flights_.clear();
    flights_.resize(kPrefetchWindow);
    std::vector<std::size_t> free_slots;
    for (std::size_t slot = kPrefetchWindow; slot > 0; --slot) free_slots.push_back(slot - 1);
    std::size_t next = 0;
    std::uint64_t in_flight_bytes = 0;
    while (true) {
      while (next < objects_.size() && !free_slots.empty()) {
        const Entry& entry = objects_[next];
        const Lookup look = LookUp(entry);
        if (look == Lookup::kRefused) return;
        if (look == Lookup::kHeld) {
          ++next;
          continue;
        }
        // A new GET waits while the bodies in flight would exceed the budget. One GET is always allowed, so a large object is not refused.
        if (gets.in_flight() > 0 && in_flight_bytes + entry.size > config_.in_flight_bytes) break;
        const std::size_t slot = free_slots.back();
        free_slots.pop_back();
        StartFlight(gets, slot, entry);
        in_flight_bytes += entry.size;
        ++next;
      }
      if (gets.in_flight() == 0) return;

      std::vector<std::pair<std::size_t, HttpResult>> ended;
      gets.Drive(kPrefetchDriveMs, &ended);
      for (const auto& [slot, http] : ended) {
        Flight& flight = flights_[slot];
        const Entry& entry = *flight.entry;
        in_flight_bytes -= entry.size;
        free_slots.push_back(slot);
        Attempt attempt = Finish(flight, http);
        std::string().swap(flight.body);  // the body is committed or refused; nothing keeps it after this
        if (attempt.status != PrefetchStatus::kComplete) {
          Fail(entry, attempt);
          return;
        }
        if (!Committed(entry, flight.ended.delivered)) return;
      }
    }
  }

  PrefetchResult TakeResult() { return std::move(result_); }

 private:
  enum class Lookup { kFetch, kHeld, kRefused };

  // An object the store has accepted and not yet flushed: counted once the store holds it.
  struct Pending {
    const Entry* entry;
    std::uint64_t bytes;
  };

  // One object in flight: its entry, the body as it has arrived, and what its transfer has seen.
  struct Flight {
    const Entry* entry = nullptr;
    std::unique_ptr<Hasher> hasher;
    std::string body;
    Ended ended;
    std::uint64_t last_byte_ms = 0;
  };

  void Report() {
    if (config_.progress) config_.progress(done_, total_);
  }

  // The held check the run has always made before an object is requested: a name held at its size is not requested; a name held at
  // another size is not skipped, and the run ends by name.
  Lookup LookUp(const Entry& entry) {
    if (!store_.Has(entry.sha256)) return Lookup::kFetch;
    if (store_.HoldsSized(entry.sha256, entry.size, entry.bytes)) {
      ++result_.held;
      done_ += entry.size;
      Report();
      return Lookup::kHeld;
    }
    Attempt attempt;
    attempt.status = PrefetchStatus::kHeldWrongSize;
    attempt.detail = "held at another size than the manifest's";
    Fail(entry, attempt);
    return Lookup::kRefused;
  }

  void Stored(const Entry& entry, std::uint64_t stored_bytes) {
    ++result_.fetched;
    result_.bytes_fetched += stored_bytes;
    env_.Event(EventLevel::kDebug, "cdn_prefetch_object",
               {{"label", entry.label}, {"name", FormatHex64(entry.name)}, {"sha256", entry.sha256}, {"bytes", entry.size}});
  }

  // Counts one object the store has accepted, and flushes the store once a window of them is pending. Returns false when that flush is
  // refused: the run has ended, and its failure is the batch's, not this object's.
  bool Committed(const Entry& entry, std::uint64_t stored_bytes) {
    pending_.push_back(Pending{&entry, stored_bytes});
    if (pending_.size() < kPrefetchWindow) return true;
    return FlushOrEnd();
  }

  // Flushes the pending objects. When the store holds them, each is counted and its event written; when it does not, none is, and the
  // attempt says why.
  Attempt FlushBatch() {
    if (pending_.empty()) return Attempt();
    const StoreStatus status = store_.Flush();
    if (status == StoreStatus::kOk) {
      for (const Pending& p : pending_) Stored(*p.entry, p.bytes);
    }
    pending_.clear();
    return status == StoreStatus::kOk ? Attempt() : StoreFailure(status);
  }

  // Flushes the pending objects. A refused flush ends the run: none of the batch is held, and none of its objects is the failure. Returns
  // false when the run has ended.
  bool FlushOrEnd() {
    const std::size_t batch = pending_.size();
    const Attempt flushed = FlushBatch();
    if (flushed.status == PrefetchStatus::kComplete) return true;
    FailBatch(flushed, batch);
    return false;
  }

  // Ends the run because the store refused a window's flush. The failure names no object: none of the window's objects is at fault, and
  // none of them is held. The detail says how many were not held.
  void FailBatch(const Attempt& flushed, std::size_t batch) {
    result_.status = flushed.status;
    result_.failed_sha256.clear();
    result_.detail = flushed.detail + "; not held: " + std::to_string(batch) + " of the window's objects";
    result_.http_status = flushed.http_status;
    env_.Event(EventLevel::kError, "cdn_prefetch_failed",
               {{"reason", ReasonOf(flushed.status)}, {"detail", result_.detail}, {"objects", batch}});
  }

  // The run ends here. The objects committed before it are flushed first, so the store holds them and the next launch resumes from them;
  // when that flush fails, the detail says so. The object's own bytes, if any, were aborted before.
  void Fail(const Entry& entry, Attempt attempt) {
    if (!pending_.empty()) {
      const Attempt flushed = FlushBatch();
      if (flushed.status != PrefetchStatus::kComplete) attempt.detail += "; the objects committed before it were not held: " + flushed.detail;
    }
    result_.status = attempt.status;
    result_.failed_sha256 = entry.sha256;
    result_.detail = attempt.detail;
    result_.http_status = attempt.http_status;
    if (IsRefusal(attempt.status)) {
      std::vector<Field> fields = {{"label", entry.label},
                                   {"name", FormatHex64(entry.name)},
                                   {"sha256", entry.sha256},
                                   {"reason", ReasonOf(attempt.status)}};
      if (!attempt.actual_sha256.empty()) fields.emplace_back("actual_sha256", attempt.actual_sha256);
      env_.Event(EventLevel::kWarn, "cdn_prefetch_refused", fields);
    }
    std::vector<Field> fields = {{"label", entry.label},
                                 {"name", FormatHex64(entry.name)},
                                 {"sha256", entry.sha256},
                                 {"reason", ReasonOf(attempt.status)},
                                 {"detail", attempt.detail}};
    if (attempt.http_status != 0) fields.emplace_back("http_status", static_cast<std::uint64_t>(attempt.http_status));
    env_.Event(EventLevel::kError, "cdn_prefetch_failed", fields);
  }

  void StartFlight(ConcurrentGets& gets, std::size_t slot, const Entry& entry) {
    Flight& flight = flights_[slot];
    flight = Flight();
    flight.entry = &entry;
    flight.hasher = env_.NewHasher();
    flight.last_byte_ms = env_.NowMs();
    const std::string url = config_.base_url + "blobs/sha256/" + entry.sha256;
    gets.Start(
        slot, url,
        [this, slot](long status, const void* data, std::size_t length) -> bool { return OnBody(slot, status, data, length); },
        [this, slot]() -> bool { return KeepGoing(slot); });
  }

  bool OnBody(std::size_t slot, long status, const void* data, std::size_t length) {
    Flight& flight = flights_[slot];
    Ended& e = flight.ended;
    if (e.answer == 0) e.answer = status;
    if (status != kHttpOk && status != kHttpPartialContent) return false;  // a refused answer delivers nothing
    if (length == 0) return true;
    if (e.delivered + length > flight.entry->size) {
      e.too_long = true;
      return false;
    }
    flight.hasher->Update(data, length);
    flight.body.append(static_cast<const char*>(data), length);
    e.delivered += length;
    flight.last_byte_ms = env_.NowMs();
    done_ += length;
    Report();
    return true;
  }

  bool KeepGoing(std::size_t slot) {
    Flight& flight = flights_[slot];
    if (env_.NowMs() - flight.last_byte_ms >= config_.stall_ms) {
      flight.ended.stalled = true;
      return false;
    }
    if (config_.keep_going && !config_.keep_going()) {
      flight.ended.cancelled = true;
      return false;
    }
    return true;
  }

  // The end of one transfer: the checks, then the store. The body is stored only when it passes them.
  Attempt Finish(Flight& flight, const HttpResult& http) {
    flight.ended.http = http;
    flight.ended.digest = flight.hasher->Hex();
    const Attempt attempt = Judge(*flight.entry, config_.stall_ms, flight.ended);
    if (attempt.status != PrefetchStatus::kComplete) return attempt;
    return StoreBody(store_, *flight.entry, flight.body);
  }

  Env& env_;
  PrefetchStore& store_;
  const PrefetchConfig& config_;
  std::vector<Entry> objects_;
  std::uint64_t total_;
  std::uint64_t done_ = 0;
  PrefetchResult result_;
  std::vector<Flight> flights_;
  std::vector<Pending> pending_;
};

}  // namespace

PrefetchResult Prefetch(Env& env, PrefetchStore& store, const PrefetchConfig& config) {
  std::vector<Entry> objects;
  std::set<std::string> seen;
  std::uint64_t total = 0;
  for (const Entry& entry : config.objects) {
    if (!seen.insert(entry.sha256).second) continue;
    objects.push_back(entry);
    total += entry.size;
  }
  env.Event(EventLevel::kInfo, "cdn_prefetch_start",
            {{"objects", static_cast<std::uint64_t>(objects.size())}, {"bytes", total}, {"stall_ms", config.stall_ms}});

  FetchRun run(env, store, config, std::move(objects), total);
  std::unique_ptr<ConcurrentGets> gets = env.OpenConcurrentGets(kPrefetchWindow);
  if (gets) {
    run.RunConcurrent(*gets);
  } else {
    run.RunSerial();
  }
  run.EndRun();
  gets.reset();        // the transfers still in flight end here, and their connections close with them
  env.EndTransfers();  // the run's connection (a PC Env keeps one open between GETs) closes with the run, however it ended
  PrefetchResult result = run.TakeResult();
  env.Event(result.status == PrefetchStatus::kComplete ? EventLevel::kInfo : EventLevel::kError, "cdn_prefetch_done",
            {{"result", PrefetchStatusName(result.status)},
             {"objects", static_cast<std::uint64_t>(result.objects)},
             {"fetched", static_cast<std::uint64_t>(result.fetched)},
             {"held", static_cast<std::uint64_t>(result.held)},
             {"bytes", result.bytes_fetched}});
  return result;
}

const char* StoreStatusName(StoreStatus status) noexcept {
  switch (status) {
    case StoreStatus::kOk: return "ok";
    case StoreStatus::kNoSpace: return "no_space";
    case StoreStatus::kIoError: return "io_error";
  }
  return "unknown";
}

const char* PrefetchStatusName(PrefetchStatus status) noexcept {
  switch (status) {
    case PrefetchStatus::kComplete: return "complete";
    case PrefetchStatus::kHttpFailed: return "http_failed";
    case PrefetchStatus::kTransport: return "transport";
    case PrefetchStatus::kStalled: return "stalled";
    case PrefetchStatus::kHeldWrongSize: return "held_size_mismatch";
    case PrefetchStatus::kHashMismatch: return "hash_mismatch";
    case PrefetchStatus::kSizeMismatch: return "size_mismatch";
    case PrefetchStatus::kNoSpace: return "no_space";
    case PrefetchStatus::kStoreFailed: return "store_failed";
    case PrefetchStatus::kCancelled: return "cancelled";
  }
  return "unknown";
}

}  // namespace nevr_cdn

// Host test for the CDN store (src/cdn/cdn_store.*; docs/adr/0045-cdn-texture-delivery.md): objects appended to a few store
// files, a blob index from SHA-256 to (file, offset, sizes), a boot that reads the index and hashes nothing, a kill at any point that
// leaves an honest store, and the mount into a shadow where one open file serves many objects.
//
// Built and run by `just test-quest-data`.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "cdn/cdn_manifest.h"
#include "cdn/cdn_store.h"
#include "quest/tests/cdn_fake_env.h"
#include "quest/tests/test_check.h"

namespace {

namespace nc = nevr_cdn;
using cdn_test::FakeEnv;
using cdn_test::MakeFrame;
using cdn_test::Sha256Of;
using json = nlohmann::ordered_json;

constexpr const char* kDir = "/cache";
constexpr std::uint64_t kArchive = 0x2a41cf1c1d9e5d32ULL;
constexpr std::uint64_t kOther = 0x1234567890abcdefULL;
// The label the combat data is published under, its record type, and the number of records of 0 bytes in its list (the staging
// combat manifest's `empty` list, 275 records, all of one type).
constexpr const char* kCombatLabel = "combat_content";
constexpr std::uint64_t kCombatType = 0x7b9a4c9fd03f37ebULL;
constexpr std::uint64_t kCombatEmptyRecords = 275;
constexpr std::uint64_t kCombatFirstName = 0x1000;
// The fixture of the mount tests: an object's decompressed and stored sizes, its alignment, the name each label's object carries, the
// records the three labels mount on Windows (each one object), and the user an empty probe starts from.
constexpr std::uint64_t kObjectBytes = 300;
constexpr std::uint64_t kStoredBytes = 120;
constexpr std::uint32_t kObjectAlign = 16;
constexpr std::uint64_t kLobbyName = 1;
constexpr std::uint64_t kCombatName = 2;
constexpr std::uint64_t kArtName = 3;
constexpr std::size_t kMountedNamesOnWindows = 3;
constexpr std::uint32_t kUnsetUser = 99;
constexpr const char* kWindowsName = "windows-x86_64";

nc::Limits TestLimits(std::uint64_t store_file_bytes = nc::kFormatMaxStoreBytes, std::uint64_t max_files = 8) {
  nc::Limits l;
  l.ok = true;
  l.manifest_text_bytes = std::uint64_t{64} << 20;
  l.max_entries = 1000000;
  l.max_object_bytes = std::uint64_t{1} << 30;
  l.store_file_bytes = store_file_bytes;
  l.max_store_files = max_files;
  l.storage_budget = std::uint64_t{50} << 30;
  l.index_bytes = nc::kIndexBytesFor(1000000);
  return l;
}

std::unique_ptr<nc::Store> Open(FakeEnv& env, const nc::Limits& l, nc::StoreOpenInfo* info = nullptr) {
  nc::StoreOpenInfo local;
  return nc::Store::Open(env, kDir, l, info != nullptr ? info : &local);
}

// Appends one object whole through the Writer; returns its sha.
std::string Put(nc::Store& store, const std::string& frame, std::uint64_t bytes, const char** reason = nullptr) {
  const char* why = "";
  std::unique_ptr<nc::Store::Writer> w = store.Begin(frame.size(), &why);
  if (reason != nullptr) *reason = why;
  if (!w) return std::string();
  const std::string sha = Sha256Of(frame);
  QCHECK(w->Write(frame.data(), frame.size() / 2));
  QCHECK(w->Write(frame.data() + frame.size() / 2, frame.size() - frame.size() / 2));
  QCHECK(w->Commit(sha, bytes));
  return sha;
}

const std::string& Store0(FakeEnv& env) { return env.fs_->files[nc::StoreFilePath(kDir, 0)]; }
const std::string& IndexBytes(FakeEnv& env) { return env.fs_->files[nc::IndexPath(kDir)]; }

void AnEmptyDirectoryOpensEmpty() {
  FakeEnv env;
  nc::StoreOpenInfo info;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(), &info);
  QCHECK(store != nullptr);
  QCHECK(std::string(info.index) == "absent" && info.blobs == 0 && info.files == 0);
  QCHECK(!store->Has(std::string(64, 'a')) && store->Find(std::string(64, 'a')) == nullptr);
}

void ALimitsThatAreNotOkOpenNoStore() {
  FakeEnv env;
  nc::Limits l = TestLimits();
  l.ok = false;
  QCHECK(Open(env, l) == nullptr);
}

void ObjectsAreAppendedBackToBackToOneFileAndNamedByTheIndex() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string a = MakeFrame(300, 120, 'a'), b = MakeFrame(500, 200, 'b');
  const std::string sa = Put(*store, a, 300), sb = Put(*store, b, 500);
  QCHECK(Store0(env) == a + b);
  const nc::BlobLoc* la = store->Find(sa);
  const nc::BlobLoc* lb = store->Find(sb);
  QCHECK(la != nullptr && lb != nullptr);
  if (la != nullptr && lb != nullptr) {
    QCHECK(la->file == 0 && la->offset == 0 && la->size == 120 && la->bytes == 300);
    QCHECK(lb->file == 0 && lb->offset == 120 && lb->size == 200 && lb->bytes == 500);
  }
  QCHECK(store->blob_count() == 2 && store->file_count() == 1 && store->held_bytes() == 320);
  QCHECK(env.fs_->files.count(nc::StoreFilePath(kDir, 1)) == 0);  // one file, not one per object
}

void TheIndexIsAHeaderAndOneFixedRecordPerObjectWithItsCrc() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string a = MakeFrame(300, 120, 'a');
  const std::string sa = Put(*store, a, 300);
  const std::string& idx = IndexBytes(env);
  QCHECK(idx.size() == nc::kIndexHeaderBytes + nc::kIndexRecordBytes);
  QCHECK(idx.compare(0, 8, "NEVRCARG") == 0);
  std::uint32_t version = 0, recordBytes = 0;
  std::memcpy(&version, idx.data() + 8, 4);
  std::memcpy(&recordBytes, idx.data() + 12, 4);
  QCHECK(version == nc::kIndexVersion && recordBytes == nc::kIndexRecordBytes);
  const unsigned char* rec = reinterpret_cast<const unsigned char*>(idx.data()) + nc::kIndexHeaderBytes;
  std::string hex;
  for (int i = 0; i < 32; ++i) {
    char buf[3];
    std::snprintf(buf, sizeof(buf), "%02x", rec[i]);
    hex += buf;
  }
  QCHECK(hex == sa);
  std::uint32_t file = 9, offset = 9, size = 0, bytes = 0, crc = 0;
  std::memcpy(&file, rec + 32, 4);
  std::memcpy(&offset, rec + 36, 4);
  std::memcpy(&size, rec + 40, 4);
  std::memcpy(&bytes, rec + 44, 4);
  std::memcpy(&crc, rec + 48, 4);
  QCHECK(file == 0 && offset == 0 && size == 120 && bytes == 300);
  QCHECK(crc == nc::Crc32(rec, 48));
}

void TheCrcIsTheStandardOne() {
  QCHECK(nc::Crc32("123456789", 9) == 0xCBF43926u);
  QCHECK(nc::Crc32("", 0) == 0u);
}

void ABootReadsTheIndexAndHashesNothing() {
  FakeEnv env;
  std::string sa, sb;
  {
    std::unique_ptr<nc::Store> store = Open(env, TestLimits());
    sa = Put(*store, MakeFrame(300, 120, 'a'), 300);
    sb = Put(*store, MakeFrame(500, 200, 'b'), 500);
  }
  env.blob_bytes_read = 0;
  nc::StoreOpenInfo info;
  std::unique_ptr<nc::Store> again = Open(env, TestLimits(), &info);
  QCHECK(again != nullptr && std::string(info.index) == "ok");
  QCHECK(info.blobs == 2 && info.files == 1 && info.dropped == 0 && info.bytes == 320);
  QCHECK(again->Has(sa) && again->Has(sb));
  QCHECK(env.blob_bytes_read == 0);  // no object was read: it was hashed once, when it arrived
  QCHECK(env.open_blobs() == 0);     // and no file is held open by Open itself
}

void AStoreFileRollsWhenTheNextObjectWouldPassItsBound() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(/*store_file_bytes=*/250, /*max_files=*/2));
  const std::string s1 = Put(*store, MakeFrame(10, 100, '1'), 10);
  const std::string s2 = Put(*store, MakeFrame(10, 100, '2'), 10);
  const std::string s3 = Put(*store, MakeFrame(10, 100, '3'), 10);  // 200 + 100 > 250: the second file
  QCHECK(store->Find(s1)->file == 0 && store->Find(s2)->file == 0);
  QCHECK(store->Find(s3) != nullptr && store->Find(s3)->file == 1 && store->Find(s3)->offset == 0);
  QCHECK(env.fs_->files[nc::StoreFilePath(kDir, 0)].size() == 200);
  QCHECK(env.fs_->files[nc::StoreFilePath(kDir, 1)].size() == 100);
  QCHECK(store->file_count() == 2);
}

void TheFileCountIsHeldToTheDescriptorBudget() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(250, 2));
  const char* reason = "";
  Put(*store, MakeFrame(10, 200, '1'), 10);
  Put(*store, MakeFrame(10, 200, '2'), 10);
  const std::string third = Put(*store, MakeFrame(10, 200, '3'), 10, &reason);  // would be a third file
  QCHECK(third.empty() && std::string(reason) == "no_store_file");
  QCHECK(store->blob_count() == 2);
}

void AnObjectLargerThanAStoreFileIsRefusedByName() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(250, 2));
  const char* reason = "";
  const std::string s = Put(*store, MakeFrame(10, 251, 'x'), 10, &reason);
  QCHECK(s.empty() && std::string(reason) == "too_large");
}

void AnAbortedObjectLeavesTheFileAsItWas() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  Put(*store, MakeFrame(300, 120, 'a'), 300);
  const std::string before = Store0(env);
  const char* why = "";
  {
    std::unique_ptr<nc::Store::Writer> w = store->Begin(500, &why);
    QCHECK(w != nullptr);
    const std::string junk(300, 'j');
    QCHECK(w->Write(junk.data(), junk.size()));
    QCHECK(Store0(env).size() == before.size() + 300);
    w->Abort();
  }
  QCHECK(Store0(env) == before);
  {
    std::unique_ptr<nc::Store::Writer> w = store->Begin(500, &why);
    const std::string junk(300, 'j');
    QCHECK(w->Write(junk.data(), junk.size()));
  }  // destroyed with neither Commit nor Abort
  QCHECK(Store0(env) == before);
  QCHECK(store->blob_count() == 1 && IndexBytes(env).size() == nc::kIndexHeaderBytes + nc::kIndexRecordBytes);
  // And the next object goes where the failed one began.
  const std::string sb = Put(*store, MakeFrame(500, 200, 'b'), 500);
  QCHECK(store->Find(sb)->offset == 120);
}

void OnlyOneWriterIsLiveAtATime() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const char* why = "";
  std::unique_ptr<nc::Store::Writer> w = store->Begin(100, &why);
  QCHECK(w != nullptr);
  std::unique_ptr<nc::Store::Writer> w2 = store->Begin(100, &why);
  QCHECK(w2 == nullptr && std::string(why) == "writer_live");
  w.reset();
  QCHECK(store->Begin(100, &why) != nullptr);
}

// EndWrites closes the append handle so a mount can open the file (the PC's share modes, cdn_fake_env.h windows_sharing); while a
// Writer is live it leaves the handle open, so that object still completes; while a mount holds the file, the next Begin
// uses the next file.
void EndWritesLetsTheFileBeOpenedAndSparesALiveWriter() {
  FakeEnv env;
  env.windows_sharing = true;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string frame = MakeFrame(300, 120, 'a');
  const char* why = "";
  std::unique_ptr<nc::Store::Writer> w = store->Begin(frame.size(), &why);
  QCHECK(w != nullptr);
  store->EndWrites();
  QCHECK(w->Write(frame.data(), frame.size()) && w->Commit(Sha256Of(frame), 300));
  std::int64_t handle = 0;
  std::uint64_t size = 0;
  QCHECK(!env.OpenBlob(nc::StoreFilePath(kDir, 0), &handle, &size));  // the append handle is still open
  store->EndWrites();
  QCHECK(env.OpenBlob(nc::StoreFilePath(kDir, 0), &handle, &size) && size == frame.size());
  // A mount holds file 0: the next object goes into file 1, and the one after it follows it there.
  const std::string sb = Put(*store, MakeFrame(301, 127, 'b'), 301);
  QCHECK(!sb.empty() && store->Find(sb)->file == 1 && store->Find(sb)->offset == 0);
  env.CloseBlob(handle);
  const std::string sc = Put(*store, MakeFrame(302, 133, 'c'), 302);
  QCHECK(!sc.empty() && store->Find(sc)->file == 1 && store->Find(sc)->offset == 127);
}

// With the last file it may use held by a mount, there is no next file to go to: the object is refused as open_failed.
void AHeldStoreFileAtTheFileLimitIsRefused() {
  FakeEnv env;
  env.windows_sharing = true;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(nc::kFormatMaxStoreBytes, 1));
  QCHECK(!Put(*store, MakeFrame(300, 120, 'a'), 300).empty());
  store->EndWrites();
  std::int64_t handle = 0;
  std::uint64_t size = 0;
  QCHECK(env.OpenBlob(nc::StoreFilePath(kDir, 0), &handle, &size));
  const char* reason = "";
  QCHECK(Put(*store, MakeFrame(301, 127, 'b'), 301, &reason).empty() && std::string(reason) == "open_failed");
  env.CloseBlob(handle);
}

void AFullDiskFailsTheWriteAndTheBytesAreGivenBack() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  Put(*store, MakeFrame(300, 120, 'a'), 300);
  env.disk_bytes_left = 50;
  const char* why = "";
  std::unique_ptr<nc::Store::Writer> w = store->Begin(200, &why);
  const std::string junk(100, 'j');
  QCHECK(!w->Write(junk.data(), junk.size()));
  w->Abort();
  QCHECK(Store0(env).size() == 120);
}

void ATornIndexRecordIsCutOffAtTheNextBoot() {
  FakeEnv env;
  std::string sa;
  {
    std::unique_ptr<nc::Store> store = Open(env, TestLimits());
    sa = Put(*store, MakeFrame(300, 120, 'a'), 300);
  }
  env.fs_->files[nc::IndexPath(kDir)] += std::string(20, '\x7f');  // a record cut by a kill
  nc::StoreOpenInfo info;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(), &info);
  QCHECK(std::string(info.index) == "tail_cut" && info.blobs == 1 && store->Has(sa));
  QCHECK(IndexBytes(env).size() == nc::kIndexHeaderBytes + nc::kIndexRecordBytes);
}

void ARecordWithABadCrcEndsTheIndexThere() {
  FakeEnv env;
  std::string sa, sb, sc;
  {
    std::unique_ptr<nc::Store> store = Open(env, TestLimits());
    sa = Put(*store, MakeFrame(300, 120, 'a'), 300);
    sb = Put(*store, MakeFrame(500, 200, 'b'), 500);
    sc = Put(*store, MakeFrame(500, 200, 'c'), 500);
  }
  env.fs_->files[nc::IndexPath(kDir)][nc::kIndexHeaderBytes + nc::kIndexRecordBytes + 40] ^= 0x01;  // the second record's size
  nc::StoreOpenInfo info;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(), &info);
  QCHECK(std::string(info.index) == "tail_cut");
  QCHECK(store->Has(sa) && !store->Has(sb) && !store->Has(sc));  // what follows a record that cannot be trusted is not trusted either
}

void AnIndexWithAWrongHeaderIsResetAndWorksAgain() {
  FakeEnv env;
  env.fs_->files[nc::IndexPath(kDir)] = std::string(200, 'q');
  nc::StoreOpenInfo info;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(), &info);
  QCHECK(store != nullptr && std::string(info.index) == "invalid" && info.blobs == 0);
  const std::string sa = Put(*store, MakeFrame(300, 120, 'a'), 300);
  QCHECK(IndexBytes(env).compare(0, 8, "NEVRCARG") == 0);
  QCHECK(IndexBytes(env).size() == nc::kIndexHeaderBytes + nc::kIndexRecordBytes);
  QCHECK(Open(env, TestLimits())->Has(sa));
}

void BytesNoRecordNamesAreCutOffBeforeTheNextObject() {
  FakeEnv env;
  std::string sa;
  {
    std::unique_ptr<nc::Store> store = Open(env, TestLimits());
    sa = Put(*store, MakeFrame(300, 120, 'a'), 300);
  }
  env.fs_->files[nc::StoreFilePath(kDir, 0)] += std::string(77, 'o');  // an object whose index record was never written
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  QCHECK(Store0(env).size() == 197);  // Open leaves the file alone: it is a read
  const std::string sb = Put(*store, MakeFrame(500, 200, 'b'), 500);
  QCHECK(store->Find(sb)->offset == 120);  // the orphan was given back
  QCHECK(Store0(env).size() == 320);
  QCHECK(store->Has(sa));
}

void ARecordPastTheEndOfItsStoreFileIsDroppedAndCounted() {
  FakeEnv env;
  std::string sa, sb;
  {
    std::unique_ptr<nc::Store> store = Open(env, TestLimits());
    sa = Put(*store, MakeFrame(300, 120, 'a'), 300);
    sb = Put(*store, MakeFrame(500, 200, 'b'), 500);
  }
  env.fs_->files[nc::StoreFilePath(kDir, 0)].resize(250);  // cut short: the second object is not whole
  nc::StoreOpenInfo info;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(), &info);
  QCHECK(info.dropped == 1 && info.blobs == 1 && store->Has(sa) && !store->Has(sb));
  QCHECK(info.bytes == 120);
}

void ARecordNamingAFileThatIsNotThereIsDropped() {
  FakeEnv env;
  std::string sa;
  {
    std::unique_ptr<nc::Store> store = Open(env, TestLimits(250, 4));
    sa = Put(*store, MakeFrame(10, 200, '1'), 10);
    Put(*store, MakeFrame(10, 200, '2'), 10);  // file 1
  }
  env.fs_->files.erase(nc::StoreFilePath(kDir, 1));
  nc::StoreOpenInfo info;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(250, 4), &info);
  QCHECK(info.dropped == 1 && info.blobs == 1 && store->Has(sa));
}

void ARecordNamingAFileBeyondTheLimitIsDropped() {
  FakeEnv env;
  {
    std::unique_ptr<nc::Store> store = Open(env, TestLimits(250, 4));
    Put(*store, MakeFrame(10, 200, '1'), 10);
    Put(*store, MakeFrame(10, 200, '2'), 10);  // file 1
  }
  nc::StoreOpenInfo info;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(250, 1), &info);  // the device now allows one file
  QCHECK(info.blobs == 1 && info.dropped == 1);
}

void VerifyReadsEveryObjectBackAndFindsAFlippedByte() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  Put(*store, MakeFrame(300, 120, 'a'), 300);
  const std::string sb = Put(*store, MakeFrame(500, 200, 'b'), 500);
  std::size_t checked = 0;
  QCHECK(store->Verify(&checked) == 0 && checked == 2);
  env.fs_->files[nc::StoreFilePath(kDir, 0)][150] ^= 0x40;  // inside the second object
  QCHECK(store->Verify(&checked) == 1 && checked == 2);
  (void)sb;
}

// ── the mount ────────────────────────────────────────────────────────────────────────────────────────────────────────────
nc::Entry MakeEntry(const char* label, std::uint64_t type, std::uint64_t name, const std::string& frame, std::uint64_t bytes,
                    std::uint32_t align = 16) {
  nc::Entry e;
  e.label = label;
  e.platform = "android-arm64";
  e.type = type;
  e.name = name;
  e.sha256 = Sha256Of(frame);
  e.size = frame.size();
  e.bytes = bytes;
  e.align = align;
  return e;
}

void AMountGivesOneHandleForManyObjectsAndOneChunkForAnObject() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string a = MakeFrame(300, 120, 'a'), b = MakeFrame(500, 200, 'b');
  Put(*store, a, 300);
  Put(*store, b, 500);
  nc::Manifest m;
  m.labels = {"game"};
  m.entries = {MakeEntry("game", kArchive, 1, a, 300), MakeEntry("game", kOther, 2, b, 500, 4096), MakeEntry("game", kOther, 3, a, 300)};
  const nc::Mounted mounted = nc::Mount(env, *store, m, nc::kAndroidArm64, nc::Policy());
  QCHECK(mounted.shadow != nullptr);
  QCHECK(mounted.records == 3 && mounted.names == 3 && mounted.missing == 0 && mounted.refused == 0);
  QCHECK(mounted.files == 1 && env.open_blobs() == 1);  // three records, one open file
  QCHECK(mounted.shadow->chunk_count() == 2);           // entries 1 and 3 name the same object: one chunk
  nevr_shadow::Found f1, f2, f3;
  QCHECK(mounted.shadow->Find(kArchive, 1, &f1) && mounted.shadow->Find(kOther, 2, &f2) && mounted.shadow->Find(kOther, 3, &f3));
  QCHECK(f1.chunk == f3.chunk && f1.chunk != f2.chunk);
  QCHECK(f1.handle == f2.handle && f1.package == 0);
  QCHECK(f1.file_offset == 0 && f1.compressed == 120 && f1.decompressed == 300 && f1.size == 300 && f1.alignment == 16);
  QCHECK(f2.file_offset == 120 && f2.compressed == 200 && f2.decompressed == 500 && f2.size == 500 && f2.alignment == 4096);
  QCHECK(f1.offset_in_chunk == 0 && f2.offset_in_chunk == 0);
  // The handle the engine is given reads the stored frame at the chunk's offset.
  std::string got(200, '\0');
  std::size_t n = 0;
  QCHECK(env.ReadBlob(f2.handle, f2.file_offset, &got[0], got.size(), &n) && n == 200 && got == b);
}

void ARecordResolvesLikeTheEngineDoes() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(250, 4));
  const std::string a = MakeFrame(300, 200, 'a'), b = MakeFrame(500, 200, 'b');
  Put(*store, a, 300);
  Put(*store, b, 500);  // the second store file
  nc::Manifest m;
  m.labels = {"game"};
  m.entries = {MakeEntry("game", kArchive, 1, a, 300), MakeEntry("game", kOther, 2, b, 500)};
  const nc::Mounted mounted = nc::Mount(env, *store, m, nc::kAndroidArm64, nc::Policy());
  QCHECK(mounted.files == 2 && env.open_blobs() == 2);
  nevr_shadow::Found f1, f2;
  QCHECK(nevr_shadow::ReadLikeTheEngine(mounted.shadow->manager(), kArchive, 1, &f1));
  QCHECK(nevr_shadow::ReadLikeTheEngine(mounted.shadow->manager(), kOther, 2, &f2));
  QCHECK(f1.handle != f2.handle && f1.package != f2.package);
  QCHECK(f1.chunk >= nevr_shadow::kFirstChunkIndex);
}

void ANameWhoseBlobIsNotHeldIsLeftOutWholeAndCounted() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string a = MakeFrame(300, 120, 'a'), b = MakeFrame(500, 200, 'b');
  Put(*store, a, 300);  // b is never stored
  nc::Manifest m;
  m.labels = {"game"};
  // Name 7 has two on-disk records, one held and one not: neither mounts. Name 8 is whole.
  m.entries = {MakeEntry("game", kArchive, 7, a, 300), MakeEntry("game", kOther, 7, b, 500), MakeEntry("game", kOther, 8, a, 300)};
  const nc::Mounted mounted = nc::Mount(env, *store, m, nc::kAndroidArm64, nc::Policy());
  QCHECK(mounted.names == 1 && mounted.records == 1 && mounted.missing == 1);
  nevr_shadow::Found f;
  QCHECK(!mounted.shadow->Find(kArchive, 7, &f) && mounted.shadow->Find(kOther, 8, &f));
}

void ALabelThatIsOffAndAnotherPlatformsEntryAreNotMounted() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string a = MakeFrame(300, 120, 'a');
  Put(*store, a, 300);
  nc::Manifest m;
  m.labels = {"game", "extra", "other"};
  nc::Entry win = MakeEntry("game", kArchive, 4, a, 300);
  win.platform = "windows-x86_64";
  m.entries = {MakeEntry("game", kArchive, 1, a, 300), MakeEntry("extra", kArchive, 2, a, 300), win};
  const nc::Mounted mounted = nc::Mount(env, *store, m, nc::kAndroidArm64, nc::Policy());  // `extra` is off by code default
  QCHECK(mounted.records == 1 && mounted.labels.size() == 1 && mounted.labels[0] == "game");
  nevr_shadow::Found f;
  QCHECK(mounted.shadow->Find(kArchive, 1, &f) && !mounted.shadow->Find(kArchive, 2, &f) && !mounted.shadow->Find(kArchive, 4, &f));
  std::uint32_t user = 99;
  QCHECK(mounted.shadow->Find(kArchive, 1, &f, &user) && user == 0);
}

void PerLabelSharesSplitTheMountByLabel() {
  // MakeFrame(bytes, size): a frame whose content size is `bytes` and whose length is `size`. The names are the entries' name ids.
  constexpr std::uint64_t kFrameABytes = 300;
  constexpr std::size_t kFrameASize = 120;
  constexpr std::uint64_t kFrameBBytes = 500;
  constexpr std::size_t kFrameBSize = 200;
  constexpr std::uint64_t kWrongBytes = 301;  // one byte more than the stored frame's content size
  constexpr std::uint64_t kNameOne = 1;
  constexpr std::uint64_t kNameTwo = 2;
  constexpr std::uint64_t kNameWrong = 4;
  constexpr std::uint64_t kNameFive = 5;
  constexpr std::size_t kLabelsMounted = 2;
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string a = MakeFrame(kFrameABytes, kFrameASize, 'a'), b = MakeFrame(kFrameBBytes, kFrameBSize, 'b');
  Put(*store, a, kFrameABytes);  // b is never stored
  nc::Manifest m;
  m.labels = {"game", "extra", "other"};
  nc::Entry wrong = MakeEntry("extra", kOther, kNameWrong, a, kFrameABytes);
  wrong.bytes = kWrongBytes;  // the store holds kFrameABytes bytes: a size mismatch refuses the name
  m.entries = {MakeEntry("game", kArchive, kNameOne, a, kFrameABytes), MakeEntry("game", kOther, kNameTwo, b, kFrameBBytes), wrong,
               MakeEntry("other", kArchive, kNameFive, a, kFrameABytes)};
  nc::Policy policy;
  policy.overrides["extra"] = nc::LabelState::kOn;   // unlisted labels default to off: `extra` must be on to have a share
  policy.overrides["other"] = nc::LabelState::kOff;  // a label the policy turns off has no share
  const nc::Mounted mounted = nc::Mount(env, *store, m, nc::kAndroidArm64, policy);
  QCHECK(mounted.per_label.size() == kLabelsMounted);
  // Sorted by label: "extra" first (its one name refused), then "game" (one name mounted, one missing).
  QCHECK(mounted.per_label[0].label == "extra" && mounted.per_label[0].names == 0 && mounted.per_label[0].missing == 0 &&
         mounted.per_label[0].refused == 1);
  QCHECK(mounted.per_label[1].label == "game" && mounted.per_label[1].names == 1 && mounted.per_label[1].missing == 1 &&
         mounted.per_label[1].refused == 0);
  QCHECK(mounted.names == 1 && mounted.missing == 1 && mounted.refused == 1);
}

void ARecordOfZeroBytesPointsAtARealChunkWithSizeZero() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string a = MakeFrame(300, 120, 'a');
  Put(*store, a, 300);
  nc::Manifest m;
  m.labels = {"game"};
  m.entries = {MakeEntry("game", kArchive, 1, a, 300)};
  nc::EmptyRecord e;
  e.label = "game";
  e.type = kOther;
  e.name = 50;
  e.align = 4;
  m.empties = {e};
  const nc::Mounted mounted = nc::Mount(env, *store, m, nc::kAndroidArm64, nc::Policy());
  QCHECK(mounted.records == 2 && mounted.empty_records == 1);
  nevr_shadow::Found real, empty;
  QCHECK(mounted.shadow->Find(kArchive, 1, &real) && mounted.shadow->Find(kOther, 50, &empty));
  QCHECK(empty.size == 0 && empty.offset_in_chunk == 0 && empty.alignment == 4);
  QCHECK(empty.chunk == real.chunk);  // a chunk that exists: the engine reads the chunk a record names whatever its size
  QCHECK(empty.compressed == 120 && empty.handle == real.handle);
}

void EmptyRecordsWithNoObjectToBorrowAChunkFromAreRefused() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  nc::Manifest m;
  m.labels = {"game"};
  nc::EmptyRecord e;
  e.label = "game";
  e.type = kOther;
  e.name = 50;
  e.align = 4;
  m.empties = {e};
  const nc::Mounted mounted = nc::Mount(env, *store, m, nc::kAndroidArm64, nc::Policy());
  QCHECK(mounted.shadow == nullptr && mounted.refused == 1 && mounted.records == 0);
}

// A manifest text: lobby_posters with one entry of blob `a`, and combat_content with one entry of blob `b`, both on Windows. The
// combat records of 0 bytes go under the combat label (`scoped`) or in the top-level list (the legacy shape).
json WinEntry(std::uint64_t type, std::uint64_t name, const std::string& frame, std::uint64_t bytes) {
  return json{{"platform", kWindowsName}, {"type", nc::FormatHex64(type)}, {"name", nc::FormatHex64(name)},
              {"format", nc::kFormatZstdFrame}, {"sha256", Sha256Of(frame)}, {"size", frame.size()}, {"bytes", bytes}, {"align", kObjectAlign}};
}

std::string CombatDoc(const std::string& a, const std::string& b, bool scoped) {
  json combatEmpty = json::array();
  json topEmpty = json::array();
  for (std::uint64_t i = 1; i <= kCombatEmptyRecords; ++i) {
    json rec{{"type", nc::FormatHex64(kCombatType)}, {"name", nc::FormatHex64(kCombatFirstName + i)}, {"align", kObjectAlign}};
    if (scoped) {
      rec["platform"] = kWindowsName;
      combatEmpty.push_back(rec);
    } else {
      topEmpty.push_back(rec);
    }
  }
  json labels = json::object();
  labels["lobby_posters"] = json{{"entries", json::array({WinEntry(kArchive, kLobbyName, a, kObjectBytes)})}};
  // A label that sorts before combat_content, so combat's index in the mounted labels is not 0 (the test would miss `user = 0`).
  labels["art_base"] = json{{"entries", json::array({WinEntry(kArchive, kArtName, a, kObjectBytes)})}};
  json combat{{"entries", json::array({WinEntry(kArchive, kCombatName, b, kObjectBytes)})}};
  if (scoped) combat["empty"] = combatEmpty;
  labels[kCombatLabel] = combat;
  json doc{{"schema", nc::kSchema}, {"schema_version", nc::kSchemaVersion}, {"labels", labels}};
  if (!scoped) doc["empty"] = topEmpty;
  return doc.dump();
}

void EmptyRecordsOfALabelThatIsOffDoNotMount() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string a = MakeFrame(kObjectBytes, kStoredBytes, 'a');
  const std::string b = MakeFrame(kObjectBytes, kStoredBytes, 'b');
  Put(*store, a, kObjectBytes);
  Put(*store, b, kObjectBytes);
  nc::Manifest m;
  QCHECK(nc::ParseManifest(CombatDoc(a, b, false), TestLimits(), &m).status == nc::ParseStatus::kOk);
  nc::Policy policy;
  policy.overrides[kCombatLabel] = nc::LabelState::kOff;
  const nc::Mounted mounted = nc::Mount(env, *store, m, nc::kWindowsX64, policy);
  QCHECK(mounted.empty_records == 0 && mounted.records == 1);
  QCHECK(mounted.refused == 0);  // an off label is skipped, not refused: its records are not a fault of the set
  QCHECK(mounted.shadow != nullptr);
  nevr_shadow::Found f;
  for (std::uint64_t i = 1; mounted.shadow != nullptr && i <= kCombatEmptyRecords; ++i) {
    QCHECK(!mounted.shadow->Find(kCombatType, kCombatFirstName + i, &f));
  }
}

void LabelScopedEmptiesMountWithTheirLabelOnTheirPlatform() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string a = MakeFrame(kObjectBytes, kStoredBytes, 'a');
  const std::string b = MakeFrame(kObjectBytes, kStoredBytes, 'b');
  Put(*store, a, kObjectBytes);
  Put(*store, b, kObjectBytes);
  nc::Manifest m;
  QCHECK(nc::ParseManifest(CombatDoc(a, b, true), TestLimits(), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.empties.size() == kCombatEmptyRecords);
  nc::Policy on;
  on.overrides[kCombatLabel] = nc::LabelState::kOn;
  on.overrides["art_base"] = nc::LabelState::kOn;
  {
    const nc::Mounted mounted = nc::Mount(env, *store, m, nc::kWindowsX64, on);
    QCHECK(mounted.empty_records == kCombatEmptyRecords && mounted.records == kCombatEmptyRecords + kMountedNamesOnWindows);
    const auto combat = std::find(mounted.labels.begin(), mounted.labels.end(), kCombatLabel);
    QCHECK(combat != mounted.labels.end());
    if (mounted.shadow == nullptr || combat == mounted.labels.end()) return;
    const std::uint32_t combatIndex = static_cast<std::uint32_t>(combat - mounted.labels.begin());
    nevr_shadow::Found real;
    std::uint32_t user = kUnsetUser;
    QCHECK(combatIndex == 1);
    QCHECK(mounted.shadow->Find(kArchive, kCombatName, &real, &user) && user == combatIndex);
    for (std::uint64_t i = 1; i <= kCombatEmptyRecords; ++i) {
      nevr_shadow::Found empty;
      std::uint32_t emptyUser = kUnsetUser;
      QCHECK(mounted.shadow->Find(kCombatType, kCombatFirstName + i, &empty, &emptyUser));
      QCHECK(empty.size == 0 && empty.chunk == real.chunk && emptyUser == combatIndex);
    }
  }
  {
    nc::Policy off;
    off.overrides[kCombatLabel] = nc::LabelState::kOff;
    const nc::Mounted mounted = nc::Mount(env, *store, m, nc::kWindowsX64, off);
    QCHECK(mounted.empty_records == 0 && mounted.records == 1);
    QCHECK(mounted.refused == 0);  // skipped as off, not refused as having no object to name
  }
  {
    // Another platform: the combat entries and their records are not this platform's, so nothing mounts.
    const nc::Mounted mounted = nc::Mount(env, *store, m, nc::kAndroidArm64, on);
    QCHECK(mounted.empty_records == 0 && mounted.records == 0 && mounted.shadow == nullptr && mounted.refused == 0);
  }
}

// One label holding both platforms' records, in the shape tools/cmd/cargo-merge writes when it joins a Quest set into a label of PC
// records (the base's entries and records of 0 bytes first, then the added ones, each with its platform): the same name has a PC
// record (CModelCRWin10) and a Quest one (CModelCRAndroid), and each platform has a record of 0 bytes (CGLightMapResource
// Win10GPU / AndroidGPU). A client mounts only its own platform's records, and its records of 0 bytes name its own objects' chunk.
constexpr std::uint64_t kModelPc = 0xea51a0d76eb90142ULL;       // CModelCRWin10
constexpr std::uint64_t kModelQuest = 0x042c7bbb8da4211cULL;    // CModelCRAndroid
constexpr std::uint64_t kLightmapPc = 0x7b9a4c9fd03f37ebULL;    // CGLightMapResourceWin10GPU
constexpr std::uint64_t kLightmapQuest = 0x8cce0f0b134fc0edULL; // CGLightMapResourceAndroidGPU
constexpr std::uint64_t kSharedName = 0xc1;
constexpr std::uint64_t kEmptyName = 0xe1;
constexpr const char* kAndroidName = "android-arm64";

json PlatformEntry(const char* platform, std::uint64_t type, std::uint64_t name, const std::string& frame, std::uint64_t bytes) {
  json e = WinEntry(type, name, frame, bytes);
  e["platform"] = platform;
  return e;
}

json EmptyOf(const char* platform, std::uint64_t type, std::uint64_t name) {
  return json{{"platform", platform}, {"type", nc::FormatHex64(type)}, {"name", nc::FormatHex64(name)}, {"align", kObjectAlign}};
}

void OneLabelOfBothPlatformsMountsOnlyThisPlatformsRecords() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string pc = MakeFrame(kObjectBytes, kStoredBytes, 'p');
  const std::string quest = MakeFrame(kObjectBytes, kStoredBytes, 'q');
  Put(*store, pc, kObjectBytes);
  Put(*store, quest, kObjectBytes);
  json combat{{"entries", json::array({PlatformEntry(kWindowsName, kModelPc, kSharedName, pc, kObjectBytes),
                                       PlatformEntry(kAndroidName, kModelQuest, kSharedName, quest, kObjectBytes)})},
              {"empty", json::array({EmptyOf(kWindowsName, kLightmapPc, kEmptyName), EmptyOf(kAndroidName, kLightmapQuest, kEmptyName)})}};
  json doc{{"schema", nc::kSchema}, {"schema_version", nc::kSchemaVersion}, {"labels", {{kCombatLabel, combat}}}, {"empty", json::array()}};
  nc::Manifest m;
  QCHECK(nc::ParseManifest(doc.dump(), TestLimits(), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.entries.size() == 2 && m.empties.size() == 2 && m.refused.empty());
  struct Side {
    const nc::Platform& platform;
    std::uint64_t mine, theirs, myEmpty, theirEmpty;
    std::string frame;
  };
  const Side sides[] = {{nc::kAndroidArm64, kModelQuest, kModelPc, kLightmapQuest, kLightmapPc, quest},
                        {nc::kWindowsX64, kModelPc, kModelQuest, kLightmapPc, kLightmapQuest, pc}};
  for (const Side& side : sides) {
    const nc::Mounted mounted = nc::Mount(env, *store, m, side.platform, nc::Policy());
    QCHECK(mounted.records == 2 && mounted.empty_records == 1 && mounted.refused == 0 && mounted.shadow != nullptr);
    if (mounted.shadow == nullptr) continue;
    nevr_shadow::Found real, empty, none;
    QCHECK(mounted.shadow->Find(side.mine, kSharedName, &real) && real.size == kObjectBytes);
    QCHECK(mounted.shadow->Find(side.myEmpty, kEmptyName, &empty) && empty.size == 0 && empty.chunk == real.chunk);
    QCHECK(!mounted.shadow->Find(side.theirs, kSharedName, &none));
    QCHECK(!mounted.shadow->Find(side.theirEmpty, kEmptyName, &none));
  }
}

void NothingToMountGivesANullShadowAndHoldsNoFile() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const nc::Mounted mounted = nc::Mount(env, *store, nc::Manifest(), nc::kAndroidArm64, nc::Policy());
  QCHECK(mounted.shadow == nullptr && env.open_blobs() == 0);
}

void AStoreFileThatCannotBeOpenedFailsItsNamesAndLeaksNothing() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string a = MakeFrame(300, 120, 'a');
  Put(*store, a, 300);
  env.fs_->files.erase(nc::StoreFilePath(kDir, 0));  // gone after the store was opened
  nc::Manifest m;
  m.labels = {"game"};
  m.entries = {MakeEntry("game", kArchive, 1, a, 300)};
  const nc::Mounted mounted = nc::Mount(env, *store, m, nc::kAndroidArm64, nc::Policy());
  QCHECK(mounted.shadow == nullptr && mounted.refused == 1 && env.open_blobs() == 0);
}

void TheHexFormIsTheManifestsForm() {
  QCHECK(nc::FormatHex64(0) == "0x0");
  QCHECK(nc::FormatHex64(0x2a41cf1c1d9e5d32ULL) == "0x2a41cf1c1d9e5d32");
  QCHECK(nc::FormatHex64(0xffffffffffffffffULL) == "0xffffffffffffffff");
}

// The batched commit (Defer, then Flush): the objects of the prefetch's window are named together, one sync per store file they lie in and
// one for the index. The fixture: a first object and a second one, a store file that holds the first and not the second, and the
// batch sizes the checks use.
constexpr std::uint64_t kFirstBytes = 300;
constexpr std::uint64_t kFirstStored = 120;
constexpr std::uint64_t kSecondBytes = 500;
constexpr std::uint64_t kSecondStored = 200;
constexpr std::uint64_t kRotateAt = 250;     // a store file of this many bytes holds the first object and not the second
constexpr std::size_t kPairOfObjects = 2;
constexpr std::size_t kBatchOfThree = 3;
constexpr int kSyncsPerBatch = 2;            // the store file's sync, then the index's
constexpr int kRotatedSyncs = 3;             // a sync for each of the two store files, then the index's
constexpr int kFailingSyncsAfterData = 1;   // the index append after the data sync is the next mutating call

// Stages one object whole through the Writer, as the prefetch's sink does: its bytes are written and the next Flush names it. Returns its sha.
std::string Stage(nc::Store& store, const std::string& frame, std::uint64_t bytes) {
  const char* why = "";
  std::unique_ptr<nc::Store::Writer> w = store.Begin(frame.size(), &why);
  if (!w) return std::string();
  const std::string sha = Sha256Of(frame);
  QCHECK(w->Write(frame.data(), frame.size()));
  QCHECK(w->Defer(sha, bytes));
  return sha;
}

void DeferredObjectsAreHeldOnlyOnceAFlushNamesThem() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string a = MakeFrame(kFirstBytes, kFirstStored, 'a');
  const std::string b = MakeFrame(kSecondBytes, kSecondStored, 'b');
  const std::string sa = Stage(*store, a, kFirstBytes);
  const std::string sb = Stage(*store, b, kSecondBytes);
  QCHECK(store->staged_count() == kPairOfObjects);
  QCHECK(!store->Has(sa) && !store->Has(sb) && store->blob_count() == 0);
  QCHECK(IndexBytes(env).empty());  // no record names them yet
  QCHECK(store->Flush());
  QCHECK(store->staged_count() == 0);
  QCHECK(store->Has(sa) && store->Has(sb) && store->blob_count() == kPairOfObjects);
  QCHECK(IndexBytes(env).size() == nc::kIndexHeaderBytes + kPairOfObjects * nc::kIndexRecordBytes);
  QCHECK(Store0(env) == a + b);
}

void AFlushSyncsItsFileOnceAndTheIndexOnce() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const int before = env.syncs;
  for (std::size_t i = 0; i < kBatchOfThree; ++i) {
    Stage(*store, MakeFrame(kFirstBytes, kFirstStored, static_cast<char>('a' + i)), kFirstBytes);
  }
  QCHECK(store->Flush());
  QCHECK(env.syncs - before == kSyncsPerBatch);  // not one sync per object: three objects, two syncs
  QCHECK(store->blob_count() == kBatchOfThree);
}

void AStagedBatchIsNotNamedBeforeAFlushAndAReopenCutsIt() {
  FakeEnv env;
  {
    std::unique_ptr<nc::Store> store = Open(env, TestLimits());
    Stage(*store, MakeFrame(kFirstBytes, kFirstStored, 'a'), kFirstBytes);
    // no Flush: the process ends here, with the object's bytes written and no record for them
  }
  std::unique_ptr<nc::Store> again = Open(env, TestLimits());
  QCHECK(again->blob_count() == 0);
  const std::string c = MakeFrame(kSecondBytes, kSecondStored, 'c');
  const std::string sc = Put(*again, c, kSecondBytes);
  QCHECK(Store0(env) == c);  // the unnamed bytes were cut before the next object
  const nc::BlobLoc* loc = again->Find(sc);
  QCHECK(loc != nullptr && loc->offset == 0);
}

void ACommitIsRefusedWhileAnObjectIsStaged() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string a = MakeFrame(kFirstBytes, kFirstStored, 'a');
  const std::string b = MakeFrame(kSecondBytes, kSecondStored, 'b');
  const std::string sa = Stage(*store, a, kFirstBytes);
  const char* why = "";
  std::unique_ptr<nc::Store::Writer> w = store->Begin(b.size(), &why);
  if (!w) return;
  QCHECK(w->Write(b.data(), b.size()));
  QCHECK(!w->Commit(Sha256Of(b), kSecondBytes));  // a staged batch is Flush's alone: this object's bytes are given back
  QCHECK(store->Flush());
  QCHECK(store->Has(sa) && !store->Has(Sha256Of(b)) && store->blob_count() == 1);
  QCHECK(Store0(env) == a);
}

void AFailedDataSyncHoldsNothingAndTheBatchIsCutAtTheNextObject() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string sa = Stage(*store, MakeFrame(kFirstBytes, kFirstStored, 'a'), kFirstBytes);
  const std::string sb = Stage(*store, MakeFrame(kSecondBytes, kSecondStored, 'b'), kSecondBytes);
  env.stop_after = env.mutating_ops;  // the next mutating call fails: the data sync
  QCHECK(!store->Flush());
  env.stop_after = -1;  // the process goes on
  QCHECK(!store->Has(sa) && !store->Has(sb) && store->blob_count() == 0 && store->staged_count() == 0);
  const std::string c = MakeFrame(kFirstBytes, kFirstStored, 'c');
  const std::string sc = Put(*store, c, kFirstBytes);
  QCHECK(Store0(env) == c);  // the failed batch's bytes were cut off before c
  QCHECK(IndexBytes(env).size() == nc::kIndexHeaderBytes + nc::kIndexRecordBytes);  // the index names c and nothing else
  QCHECK(store->Has(sc) && store->blob_count() == 1);
}

void AFailedIndexAppendLeavesTheIndexAsItWas() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits());
  const std::string x = MakeFrame(kFirstBytes, kFirstStored, 'x');
  const std::string sx = Put(*store, x, kFirstBytes);
  const std::string a = MakeFrame(kFirstBytes, kFirstStored, 'a');
  const std::string sa = Stage(*store, a, kFirstBytes);
  const std::string sb = Stage(*store, MakeFrame(kSecondBytes, kSecondStored, 'b'), kSecondBytes);
  env.stop_after = env.mutating_ops + kFailingSyncsAfterData;  // the data sync passes, the index append fails
  QCHECK(!store->Flush());
  env.stop_after = -1;
  QCHECK(IndexBytes(env).size() == nc::kIndexHeaderBytes + nc::kIndexRecordBytes);  // still the one record: x's
  QCHECK(store->Has(sx) && !store->Has(sa) && !store->Has(sb) && store->blob_count() == 1);
  const std::string c = MakeFrame(kSecondBytes, kSecondStored, 'c');
  Put(*store, c, kSecondBytes);
  QCHECK(Store0(env) == x + c);  // the batch's bytes after x were cut off
}

void ARotatedFileStaysSyncedUntilTheFlushThatNamesIt() {
  FakeEnv env;
  std::unique_ptr<nc::Store> store = Open(env, TestLimits(kRotateAt));
  const std::string a = MakeFrame(kFirstBytes, kFirstStored, 'a');
  const std::string b = MakeFrame(kSecondBytes, kSecondStored, 'b');
  const std::string sa = Stage(*store, a, kFirstBytes);
  const std::string sb = Stage(*store, b, kSecondBytes);  // the second object rolls to a second store file
  const int before = env.syncs;
  QCHECK(store->Flush());
  QCHECK(env.syncs - before == kRotatedSyncs);  // both store files the batch lies in, and the index
  const nc::BlobLoc* la = store->Find(sa);
  const nc::BlobLoc* lb = store->Find(sb);
  QCHECK(la != nullptr && la->file == 0 && lb != nullptr && lb->file == 1);
  QCHECK(store->file_count() == 2);
  QCHECK(Store0(env) == a && env.fs_->files[nc::StoreFilePath(kDir, 1)] == b);
}

}  // namespace

int main() {
  AnEmptyDirectoryOpensEmpty();
  ALimitsThatAreNotOkOpenNoStore();
  ObjectsAreAppendedBackToBackToOneFileAndNamedByTheIndex();
  TheIndexIsAHeaderAndOneFixedRecordPerObjectWithItsCrc();
  TheCrcIsTheStandardOne();
  ABootReadsTheIndexAndHashesNothing();
  AStoreFileRollsWhenTheNextObjectWouldPassItsBound();
  TheFileCountIsHeldToTheDescriptorBudget();
  AnObjectLargerThanAStoreFileIsRefusedByName();
  AnAbortedObjectLeavesTheFileAsItWas();
  OnlyOneWriterIsLiveAtATime();
  EndWritesLetsTheFileBeOpenedAndSparesALiveWriter();
  AHeldStoreFileAtTheFileLimitIsRefused();
  AFullDiskFailsTheWriteAndTheBytesAreGivenBack();
  ATornIndexRecordIsCutOffAtTheNextBoot();
  ARecordWithABadCrcEndsTheIndexThere();
  AnIndexWithAWrongHeaderIsResetAndWorksAgain();
  BytesNoRecordNamesAreCutOffBeforeTheNextObject();
  ARecordPastTheEndOfItsStoreFileIsDroppedAndCounted();
  ARecordNamingAFileThatIsNotThereIsDropped();
  ARecordNamingAFileBeyondTheLimitIsDropped();
  VerifyReadsEveryObjectBackAndFindsAFlippedByte();
  AMountGivesOneHandleForManyObjectsAndOneChunkForAnObject();
  ARecordResolvesLikeTheEngineDoes();
  ANameWhoseBlobIsNotHeldIsLeftOutWholeAndCounted();
  ALabelThatIsOffAndAnotherPlatformsEntryAreNotMounted();
  PerLabelSharesSplitTheMountByLabel();
  ARecordOfZeroBytesPointsAtARealChunkWithSizeZero();
  EmptyRecordsWithNoObjectToBorrowAChunkFromAreRefused();
  EmptyRecordsOfALabelThatIsOffDoNotMount();
  LabelScopedEmptiesMountWithTheirLabelOnTheirPlatform();
  OneLabelOfBothPlatformsMountsOnlyThisPlatformsRecords();
  NothingToMountGivesANullShadowAndHoldsNoFile();
  AStoreFileThatCannotBeOpenedFailsItsNamesAndLeaksNothing();
  TheHexFormIsTheManifestsForm();
  DeferredObjectsAreHeldOnlyOnceAFlushNamesThem();
  AFlushSyncsItsFileOnceAndTheIndexOnce();
  AStagedBatchIsNotNamedBeforeAFlushAndAReopenCutsIt();
  ACommitIsRefusedWhileAnObjectIsStaged();
  AFailedDataSyncHoldsNothingAndTheBatchIsCutAtTheNextObject();
  AFailedIndexAppendLeavesTheIndexAsItWas();
  ARotatedFileStaysSyncedUntilTheFlushThatNamesIt();
  if (quest_test::Failures() != 0) {
    std::fprintf(stderr, "cdn_store_test: %d check(s) failed\n", quest_test::Failures());
    return 1;
  }
  std::printf("cdn_store_test: all checks passed\n");
  return 0;
}

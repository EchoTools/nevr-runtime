// test_capture_volume_update: the REVIEW-grade body of CR15NetCaptureVolumeCS::Update, run on fake objects.
// The test includes the body (combat/capture_volume/cr15_net_capture_volume_cs_update.cpp). Every object the body reads is
// laid out as raw bytes and written at the Quest offsets the body's struct comments give (its +0x annotations), so a field
// the body reads from another offset reads other bytes. The body's own constants are not used to check the body: the
// expected values are the test's. Each fake records the game call it stands for: its receiver (`this`) and its arguments
// in separate variables, so a mutant that passes the wrong receiver or argument fails a named case.
//
// Correction to the body's own comment, recorded here because the body's text is kept as imported. Its header comment, under
// "PC vs Quest behaviour", places PC's code cave at 0x140d649c6 and cites src/runtime/combat/veilnet.cpp by line numbers that
// name other code now. The cave is the patch InstallCaptureTime writes at
// CAPTURE_DT_RVA (0xD649C6, PC VA 0x140d649c6) in src/runtime/combat/veilnet.cpp. It loads the frame time from the clock at
// +0x3c, as the body's note says; the scaling of capture progress is what that patch does.
#include <gtest/gtest.h>

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <string>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include "combat/capture_volume/cr15_net_capture_volume_cs_update.cpp"

// The body opens namespace NRadEngine for its shared types (SPeer, CClock, CTeamCS, ...) and NRadEngine::NRadGame for its game types.
using namespace NRadEngine;
using namespace NRadEngine::NRadGame;

// The five tagged literals of the body: the body gives their ADDRESSES (DAT_032cf31a and the rest), not their contents. The
// CSymbol64 hash is the aligned eight bytes at the start of each literal, which TaggedSymbol reads; the text after it is never
// read. The hash values 0x1100000000000001 (claim begin) .. 0x1100000000000005 (exited) are the test's own stand-ins.
alignas(std::uint64_t) const char DAT_032cf31a[] = "\x01\x00\x00\x00\x00\x00\x00\x11" "delegate_OnClaimBegin";
alignas(std::uint64_t) const char DAT_02cb195a[] = "\x02\x00\x00\x00\x00\x00\x00\x11" "delegate_OnPossessionChanged";
alignas(std::uint64_t) const char DAT_032cf340[] = "\x03\x00\x00\x00\x00\x00\x00\x11" "delegate_OnClaimLost";
alignas(std::uint64_t) const char DAT_032cf3d5[] = "\x04\x00\x00\x00\x00\x00\x00\x11" "delegate_OnPlayerEntered";
alignas(std::uint64_t) const char DAT_032cf3fe[] = "\x05\x00\x00\x00\x00\x00\x00\x11" "delegate_OnPlayerExited";

namespace {

using Volume = NRadEngine::NRadGame::CR15NetCaptureVolumeCS;
using VolumeCI = NRadEngine::NRadGame::SR15NetCaptureVolumeCI;
using VolumeClaim = NRadEngine::NRadGame::SR15NetCaptureVolumeClaim;
using NetGame = NRadEngine::NRadGame::CR15NetGame;
using UpdateMsg = NRadEngine::NRadGame::SR15NetCaptureVolumeUpdate;

// Quest layout, written as raw bytes (offsets from the body's struct comments).
constexpr std::size_t kVolVtableOff = 0x00;
constexpr std::size_t kVolGameSpaceOff = 0x80;
constexpr std::size_t kVolNetOff = 0xb8;
constexpr std::size_t kVolHandleMapOff = 0xd0;
constexpr std::size_t kVolCompactToSparseOff = 0xe0;
constexpr std::size_t kVolCountOff = 0xfc;
constexpr std::size_t kVolDataOff = 0x100;
constexpr std::size_t kSpaceClockOff = 0x10;
constexpr std::size_t kSpaceIdOff = 0x58;
constexpr std::size_t kClockTimeDeltaOff = 0x3c;
constexpr std::size_t kNetNumLocalUsersOff = 0xde;
constexpr std::size_t kNetLocalUserBitsOff = 0x178;
constexpr std::size_t kNetFlagsPtrOff = 0x2da0;
constexpr std::size_t kNetBytes = 0x2db0;
constexpr std::size_t kTeamVtableOff = 0x00;
constexpr std::size_t kTeamHandleMapOff = 0xd0;
constexpr std::size_t kTeamDataOff = 0x100;
// Decoy offsets for the layout mutants (never read by the real body). A 4-byte field inserted before m_handlemap moves it
// to +0xd8 and, with the padding after it kept, m_data to +0x108; a field inserted after m_handlemap moves m_data to +0x108.
constexpr std::size_t kTeamDecoyMapOff = 0xd8;
constexpr std::size_t kTeamDecoyDataOff = 0x108;
constexpr std::size_t kVolBytes = 0x110;
constexpr std::size_t kSpaceBytes = 0x80;
constexpr std::size_t kClockBytes = 0x40;
constexpr std::size_t kTeamBytes = 0x110;
constexpr std::size_t kVtableSlots = 0x40;
constexpr std::size_t kComponentIdSlot = 0x1e0 / 8;   // slot 0x1e0 of the volume's table (ComponentID)
constexpr std::size_t kIsValidSlot = 0x1d0 / 8;       // slot 0x1d0 of the team component's table (IsComponentValid)

// Per-record offsets of SR15NetCaptureVolumeCI, written as raw bytes in CiRaw.
constexpr std::size_t kCiClaimsOff = 0x08;
constexpr std::size_t kCiNumClaimsOff = 0x38;
constexpr std::size_t kCiFlagsOff = 0x40;
constexpr std::size_t kCiPossessionOff = 0x44;
constexpr std::size_t kCiClaimingTeamOff = 0x46;
constexpr std::size_t kCiCaptureTimeOff = 0x48;
constexpr std::size_t kCiInvolumeOff = 0x4c;
constexpr std::size_t kCiBytes = 0x50;

// Claim record: occupants (u16 at 0), claimers (u16 at 2), progress (float at 4).
constexpr std::size_t kClaimClaimersOff = 0x02;
constexpr std::size_t kClaimProgressOff = 0x04;

constexpr std::size_t kVolumes = 3;
constexpr std::size_t kDataEntries = 0x110;      // past the three volumes and past the 8-bit range
constexpr std::size_t kHandleEntries = 0x200;
constexpr std::size_t kTeamMapEntries = 0x20000;   // covers the handle's bits 16..31 (the junk below)
constexpr std::size_t kTeamDataEntries = 0x10;
constexpr std::size_t kTeamSlots = 2;
constexpr std::size_t kClaimTailEntries = 0x10000;
constexpr uint16_t kSparse[kVolumes] = {7, 0x101, 5};
constexpr uint16_t kGen[kVolumes] = {0x1111, 0x2222, 0x3333};
constexpr uint64_t kGameSpaceId = 0x0000010000000005ULL;   // bit 40 set: a 32-bit read loses it
constexpr uint16_t kTeamIndex = 0x105;                    // past the 8-bit range
constexpr uint32_t kTeamJunk = 0x0001;                   // handle bits 16..31: a 32-bit read of the handle indexes entry 0x10105
constexpr uint32_t kTeamHandleLow32 = kTeamIndex | (kTeamJunk << 16);
constexpr uint64_t kTeamLockWord = 0xdead;                // the handle's high half, not part of the index
constexpr unsigned kTeamLockShift = 32;                    // the lock word sits in the handle's high half
constexpr uint16_t kLocalUserBits = (5 << 5) | (1 << 10); // slot 5 in bits 5..9; bit 10 is not a slot bit
constexpr uint16_t kPlayerSlot = 5;
constexpr uint16_t kAllOccupantBits = 0xffff;          // every bit of the u16 occupant word
constexpr unsigned kOccupantBits = 16;                 // the bits of the occupant word: a slot at or past it has no occupant bit
constexpr unsigned kSlotFieldCount = 32;               // the five-bit slot field holds 0..31
constexpr unsigned kLocalUserSlotShift = 5;            // the slot field starts at bit 5
constexpr uint16_t kLocalUserNonSlotBit = 1u << 10;    // a local-user bit outside the slot field
constexpr unsigned kNetFlagBits = 16;                  // the flags word's bits, one case each
constexpr unsigned kNetFlagServerBitA = 1;             // a server-gate bit of the net flags
constexpr unsigned kNetFlagSixBit = 6;                 // the other server-gate bit
constexpr std::size_t kLastVolume = kVolumes - 1;
constexpr std::size_t kByteDecoyIndex = 5;             // the teamMap entry a byte-truncated handle read gives
constexpr uint16_t kTeamEntryTeam1 = 2;                // the teamData entry of team 1
constexpr uint32_t kAlignBothTeams = 3;
constexpr uint32_t kAlignNoTeamBit = 4;
constexpr std::size_t kRecordCount = 2;
constexpr std::size_t kPatterns = 2;
constexpr float kProgressSixteenth = 0.0625f;
constexpr float kProgressEighth = 0.125f;
constexpr float kProgressQuarter = 0.25f;
constexpr float kProgressThreeEighths = 0.375f;
constexpr float kProgressHalf = 0.5f;
constexpr float kProgressFiveEighths = 0.625f;
constexpr float kProgressThreeQuarters = 0.75f;
constexpr float kProgressSevenEighths = 0.875f;
constexpr uint64_t kNetFlagsBit1 = 0x2;
constexpr uint64_t kNetFlagsBit2 = 0x4;
constexpr uint64_t kNetFlagsBit6 = 0x40;
constexpr uint64_t kNetFlagsBits1And2 = 0x6;
constexpr uint64_t kNetFlagsBits2And6 = 0x44;
constexpr uint16_t kNoTeam = 0xffff;
constexpr uint32_t kAlignNone = 0xffffffffu;
constexpr uint32_t kAlignTeam0 = 1;
constexpr uint32_t kAlignTeam1 = 2;
constexpr float kDt = 0.125f;
constexpr float kGlobalDt = 0.5f;
constexpr float kCaptureTime = 1.0f;
constexpr float kW2lvlQ0 = 0.5f;
constexpr uint64_t kAllPeersValue = 0x00000000a11bee55ULL;
constexpr uint64_t kReliableValue = 0x0000000000000010ULL;
constexpr uint64_t kActorBase = 0x5a00;
constexpr uint64_t kComponentBase = 0x7b00;
constexpr uint64_t kHashClaimBegin = 0x1100000000000001ULL;
constexpr uint64_t kHashPossessionChanged = 0x1100000000000002ULL;
constexpr uint64_t kHashClaimLost = 0x1100000000000003ULL;
constexpr uint64_t kHashPlayerEntered = 0x1100000000000004ULL;
constexpr uint64_t kHashPlayerExited = 0x1100000000000005ULL;
constexpr unsigned kFlagsServerEvent = 1;
constexpr uint64_t kUserActorLo = 0x0123456789abcdefULL;
constexpr uint64_t kUserActorHi = 0x0000fedcba987654ULL;
constexpr int kWarningLevel = 8;
constexpr char kNoTeamText[] = "Couldn't find team component on the player actor!";

}  // namespace

// The body declares these and does not define them; the test defines them (the fakes below record every call).
namespace NRadEngine {
const SPeer SPeer::kAllPeers = SPeer{kAllPeersValue};
const uint64_t CBroadcaster::kReliable = kReliableValue;
}  // namespace NRadEngine

namespace fake {

struct SendRec {
    const void* self;
    uint64_t event;
    uint64_t actor;
    uint64_t component;
    unsigned flags;
};
struct ClaimRec {
    const void* self;
    const void* ci;
    uint16_t index;
    uint16_t generation;
    float w2lq0;
};
struct IdRec {
    const void* self;
    uint16_t index;
    uint16_t generation;
};
struct UserRec {
    const void* self;
    unsigned short user;
};
struct FindRec {
    const void* self;
    const void* space;
    uint64_t lo;
    uint64_t hi;
    uint64_t name;
};
struct BcastRec {
    const void* self;
    UpdateMsg msg;
    const void* data;
    unsigned long long size;
    uint64_t peer;
    unsigned long long flags;
};
struct LogRec {
    int level;
    unsigned long long channel;
    std::string text;
};
struct ValidRec {
    const void* cs;
    uint32_t handle;
};

std::vector<SendRec> sends;
std::vector<ClaimRec> claimCalls;
std::vector<IdRec> idCalls;
std::vector<UserRec> userCalls;
std::vector<FindRec> findCalls;
std::vector<BcastRec> bcasts;
std::vector<LogRec> logs;
std::vector<ValidRec> validCalls;
int computeW2lCalls = 0;
const void* computeW2lSelf = nullptr;
int globalClockCalls = 0;
const void* globalClockSelf = nullptr;
int refreshCalls = 0;
int isValidRet = 1;
CClock* globalClock = nullptr;
SActorGUID userActor;
CTeamCS* teamCs = nullptr;
uint64_t teamHandle = 0;
std::vector<std::size_t> wrongSlotCalls;   // every call that reached a decoy slot, by slot number

// A vtable slot the body should not call: it records its own slot number. It returns 0 for any call.
template <std::size_t N>
int WrongSlot()
{
    wrongSlotCalls.push_back(N);
    return 0;
}

void Reset()
{
    sends.clear();
    claimCalls.clear();
    idCalls.clear();
    userCalls.clear();
    findCalls.clear();
    bcasts.clear();
    logs.clear();
    validCalls.clear();
    computeW2lCalls = 0;
    computeW2lSelf = nullptr;
    globalClockCalls = 0;
    globalClockSelf = nullptr;
    refreshCalls = 0;
    isValidRet = 1;
    teamCs = nullptr;
    teamHandle = 0;
    wrongSlotCalls.clear();
    userActor.lo = kUserActorLo;
    userActor.hi = kUserActorHi;
}

SComponentID ComponentID(NRadEngine::NRadGame::CR15NetCaptureVolumeCS* self, SCompactPoolHandle h)
{
    idCalls.push_back(IdRec{self, h.index, h.generation});
    SComponentID id;
    id.actor.value = kActorBase + h.index;
    id.component.value = kComponentBase + h.generation;
    return id;
}

int IsComponentValid(CTeamCS* cs, uint32_t handle)
{
    validCalls.push_back(ValidRec{cs, handle});
    return isValidRet;
}

}  // namespace fake

template <std::size_t... I>
void FillWrongSlots(std::vector<void*>& table, std::index_sequence<I...>)
{
    ((table[I] = reinterpret_cast<void*>(&fake::WrongSlot<I>)), ...);
}

namespace NRadEngine {
namespace NRadGame {

void CR15NetCaptureVolumeCS::UpdateClaims(SR15NetCaptureVolumeCI& ci, CTransfQ w2lvl, SCompactPoolHandle hvol)
{
    fake::claimCalls.push_back(fake::ClaimRec{this, &ci, hvol.index, hvol.generation, w2lvl.q[0]});
}

template <class T>
void CR15NetGame::Broadcast(const T& msg, const void* data, unsigned long long size, SPeer peer, unsigned long long flags)
{
    static_assert(std::is_same<T, UpdateMsg>::value, "the body broadcasts only the volume update");
    fake::bcasts.push_back(fake::BcastRec{this, msg, data, size, peer.value, flags});
}

SActorGUID CR15NetGame::UserActor(unsigned short user) const
{
    fake::userCalls.push_back(fake::UserRec{this, user});
    return fake::userActor;
}

}  // namespace NRadGame
}  // namespace NRadEngine

namespace NRadEngine {

void CncaGameSpace::ComputeWorldToLevel(CTransfQ& w2lvl) const
{
    ++fake::computeW2lCalls;
    fake::computeW2lSelf = this;
    w2lvl.q[0] = kW2lvlQ0;
}

CClock* CncaGameSpace::GlobalClock() const
{
    ++fake::globalClockCalls;
    fake::globalClockSelf = this;
    return fake::globalClock;
}

void CncaGameSpace::SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int flags)
{
    fake::sends.push_back(fake::SendRec{this, event.value, actor.value, component.value, flags});
}

void* CMemBlock::Get() const
{
    return m_data;
}

void CComponentHandle<CTeamCS>::Find(CncaGameSpaceMT* space, const SActorGUID& actor, CSymbol64 name)
{
    fake::findCalls.push_back(fake::FindRec{this, space, actor.lo, actor.hi, name.value});
    m_space = space;
    m_cs = fake::teamCs;
    m_handle = fake::teamHandle;
}

void CComponentHandle<CTeamCS>::RefreshCache() const
{
    ++fake::refreshCalls;
}

namespace NWriteLog {
void WriteLog(ELogLevel level, unsigned long long channel, const char* fmt, ...)
{
    fake::logs.push_back(fake::LogRec{static_cast<int>(level), channel, std::string(fmt)});
}
}  // namespace NWriteLog
}  // namespace NRadEngine

namespace {

// Real memory for one call of Update: the volume, its game space, clocks, net object, team component and tables.
struct Rig {
    std::vector<unsigned char> volMem = std::vector<unsigned char>(kVolBytes);
    std::vector<unsigned char> spaceMem = std::vector<unsigned char>(kSpaceBytes);
    std::vector<unsigned char> clockMem = std::vector<unsigned char>(kClockBytes);
    std::vector<unsigned char> globalClockMem = std::vector<unsigned char>(kClockBytes);
    std::vector<unsigned char> netMem = std::vector<unsigned char>(kNetBytes);
    std::vector<unsigned char> teamMem = std::vector<unsigned char>(kTeamBytes);
    std::vector<void*> volTable = std::vector<void*>(kVtableSlots, nullptr);
    std::vector<void*> teamTable = std::vector<void*>(kVtableSlots, nullptr);
    std::vector<uint16_t> compactToSparse = std::vector<uint16_t>(kDataEntries, 0);
    std::vector<SHandleEntry> handleMap = std::vector<SHandleEntry>(kHandleEntries);
    std::vector<VolumeCI> ci = std::vector<VolumeCI>(kDataEntries);
    // Claim records, then a tail of real memory: a read of claim index 0xffff (the body's no-claimant value) lands here.
    std::vector<VolumeClaim> claimMem = std::vector<VolumeClaim>(kDataEntries * kTeamSlots + kClaimTailEntries);
    std::vector<CTeamCS::SIndexEntry> teamMap = std::vector<CTeamCS::SIndexEntry>(kTeamMapEntries);
    std::vector<CTeamCS::STeamEntry> teamData = std::vector<CTeamCS::STeamEntry>(kTeamDataEntries);
    // Decoy handle map and team data at the decoy offsets: a shifted read of m_handlemap or m_data lands here.
    std::vector<CTeamCS::SIndexEntry> decoyMap = std::vector<CTeamCS::SIndexEntry>(kTeamMapEntries);
    std::vector<CTeamCS::STeamEntry> decoyData = std::vector<CTeamCS::STeamEntry>(kTeamDataEntries);
    uint64_t netflags = 0;

    Rig()
    {
        fake::Reset();
        // Every slot of both tables is a decoy first; the two real slots are set after it.
        FillWrongSlots(volTable, std::make_index_sequence<kVtableSlots>{});
        FillWrongSlots(teamTable, std::make_index_sequence<kVtableSlots>{});
        volTable[kComponentIdSlot] = reinterpret_cast<void*>(&fake::ComponentID);
        teamTable[kIsValidSlot] = reinterpret_cast<void*>(&fake::IsComponentValid);
        fake::teamCs = reinterpret_cast<CTeamCS*>(teamMem.data());
        fake::teamHandle = kTeamHandleLow32 | (kTeamLockWord << kTeamLockShift);
        fake::globalClock = reinterpret_cast<CClock*>(globalClockMem.data());

        unsigned char* clock = clockMem.data();
        float dt = kDt;
        std::memcpy(clock + kClockTimeDeltaOff, &dt, sizeof dt);
        float gdt = kGlobalDt;
        std::memcpy(globalClockMem.data() + kClockTimeDeltaOff, &gdt, sizeof gdt);

        unsigned char* space = spaceMem.data();
        PutPtr(space, kSpaceClockOff, clock);
        PutWord(space, kSpaceIdOff, kGameSpaceId);

        unsigned char* net = netMem.data();
        PutPtr(net, kNetFlagsPtrOff, &netflags);
        PutWord(net, kNetNumLocalUsersOff, static_cast<uint16_t>(1));
        PutWord(net, kNetLocalUserBitsOff, kLocalUserBits);

        unsigned char* team = teamMem.data();
        PutPtr(team, kTeamVtableOff, teamTable.data());
        PutPtr(team, kTeamHandleMapOff, teamMap.data());
        PutPtr(team, kTeamDataOff, teamData.data());
        teamMap[kTeamIndex].slot = 1;
        teamMap[kByteDecoyIndex].slot = kTeamEntryTeam1;     // a decoy at the byte-truncated index: team 1
        teamMap[kTeamHandleLow32].slot = kTeamEntryTeam1;   // a decoy at the index a 32-bit read of the handle gives: team 1
        teamData[1].alignment = kAlignTeam0;
        teamData[kTeamEntryTeam1].alignment = kAlignTeam1;
        // Every decoy team is "no team" (kAlignNone), so a shifted read finds no team and the team's cases fail.
        for (CTeamCS::STeamEntry& entry : decoyData)
            entry.alignment = kAlignNone;
        decoyMap[kTeamIndex].slot = kTeamEntryTeam1;
        PutPtr(team, kTeamDecoyMapOff, decoyMap.data());
        PutPtr(team, kTeamDecoyDataOff, decoyData.data());

        unsigned char* vol = volMem.data();
        PutPtr(vol, kVolVtableOff, volTable.data());
        PutPtr(vol, kVolGameSpaceOff, space);
        PutPtr(vol, kVolNetOff, net);
        PutPtr(vol, kVolHandleMapOff, handleMap.data());
        PutPtr(vol, kVolCompactToSparseOff, compactToSparse.data());
        PutWord(vol, kVolCountOff, static_cast<uint16_t>(kVolumes));
        PutPtr(vol, kVolDataOff, ci.data());

        for (std::size_t i = 0; i < kVolumes; ++i) {
            compactToSparse[i] = kSparse[i];
            handleMap[kSparse[i]].slot = static_cast<uint16_t>(i);
            handleMap[kSparse[i]].generation = kGen[i];
        }
        // Decoys past the volumes: claimed by team 0, so a read of the wrong record shows as a claim start.
        for (std::size_t i = 0; i < kDataEntries; ++i) {
            VolumeCI& c = ci[i];
            c.claims.m_data = &claimMem[i * kTeamSlots];
            c.numclaims = kTeamSlots;
            c.capturetime = kCaptureTime;
            c.possession = kNoTeam;
            c.claimingteam = kNoTeam;
            c.disabled = 0;
            c.reset = 0;
            c.dirty = 0;
            c.involume = 0;
            if (i >= kVolumes) {
                claimMem[i * kTeamSlots].claimers = 1;
                claimMem[i * kTeamSlots].occupants = kAllOccupantBits;
            }
        }
    }

    static void PutPtr(unsigned char* base, std::size_t off, const void* p)
    {
        std::memcpy(base + off, &p, sizeof p);
    }
    template <class T>
    static void PutWord(unsigned char* base, std::size_t off, T v)
    {
        std::memcpy(base + off, &v, sizeof v);
    }

    Volume* vol() { return reinterpret_cast<Volume*>(volMem.data()); }
    VolumeClaim& Claim(std::size_t comp, unsigned team) { return claimMem[comp * kTeamSlots + team]; }
    void PutNullSpaceClock() { PutPtr(spaceMem.data(), kSpaceClockOff, nullptr); }
    void PutNoLocalUsers() { PutWord(netMem.data(), kNetNumLocalUsersOff, static_cast<uint16_t>(0)); }
    void SetNetFlags(uint64_t f) { netflags = f; }
    void Run() { vol()->Update(); }
};

class CaptureVolumeUpdate : public ::testing::Test {
protected:
    void SetUp() override
    {
        rig = std::make_unique<Rig>();
    }
    std::unique_ptr<Rig> rig;
};

// ---- the gate on the net flags (the server branch and the client branch)

TEST_F(CaptureVolumeUpdate, GateServerWhenBit1Set)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->Run();
    EXPECT_EQ(fake::computeW2lCalls, 1);
    EXPECT_EQ(fake::claimCalls.size(), kVolumes);
    EXPECT_TRUE(fake::findCalls.empty());
}

TEST_F(CaptureVolumeUpdate, GateServerWhenBit6SetAndBit2Clear)
{
    rig->SetNetFlags(kNetFlagsBit6);
    rig->Run();
    EXPECT_EQ(fake::computeW2lCalls, 1);
    EXPECT_EQ(fake::claimCalls.size(), kVolumes);
    EXPECT_TRUE(fake::findCalls.empty());
}

TEST_F(CaptureVolumeUpdate, GateClientWhenBit6SetAndBit2Set)
{
    rig->SetNetFlags(kNetFlagsBits2And6);
    rig->Run();
    EXPECT_EQ(fake::computeW2lCalls, 0);
    EXPECT_TRUE(fake::claimCalls.empty());
    EXPECT_EQ(fake::findCalls.size(), 1u);
}

TEST_F(CaptureVolumeUpdate, GateClientWhenNoBits)
{
    rig->SetNetFlags(0);
    rig->Run();
    EXPECT_EQ(fake::computeW2lCalls, 0);
    EXPECT_EQ(fake::findCalls.size(), 1u);
}

TEST_F(CaptureVolumeUpdate, GateClientWhenOnlyBit2)
{
    rig->SetNetFlags(kNetFlagsBit2);
    rig->Run();
    EXPECT_EQ(fake::computeW2lCalls, 0);
    EXPECT_EQ(fake::findCalls.size(), 1u);
}

TEST_F(CaptureVolumeUpdate, GateServerWhenBit1AndBit2BothSet)
{
    rig->SetNetFlags(kNetFlagsBits1And2);
    rig->Run();
    EXPECT_EQ(fake::computeW2lCalls, 1);
    EXPECT_TRUE(fake::findCalls.empty());
}

TEST_F(CaptureVolumeUpdate, GateEveryNetFlagsBitIsGatedAsTheOriginal)
{
    for (unsigned bit = 0; bit < kNetFlagBits; ++bit) {
        SCOPED_TRACE(bit);
        fake::Reset();
        Rig r;
        r.SetNetFlags(uint64_t{1} << bit);
        r.Run();
        const bool server = (bit == kNetFlagServerBitA) || (bit == kNetFlagSixBit);
        EXPECT_EQ(fake::computeW2lCalls, server ? 1 : 0);
        EXPECT_EQ(fake::findCalls.size(), server ? 0u : 1u);
    }
}

// ---- clock and loop

TEST_F(CaptureVolumeUpdate, ClockIsTheSpaceClockWhenPresent)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->Run();
    EXPECT_EQ(fake::globalClockCalls, 0);
    // The space clock is present, so the global clock is not read; the progress it drives is checked in ClockSpaceClockDrivesProgressWhenPresent.
}

TEST_F(CaptureVolumeUpdate, ClockFallsBackToGlobalWhenAbsent)
{
    rig->PutNullSpaceClock();
    rig->SetNetFlags(kNetFlagsBit1);
    rig->claimMem[0].claimers = 1;   // team 0 sole claimant of volume 0
    rig->ci[0].claimingteam = 0;
    rig->Run();
    EXPECT_EQ(fake::globalClockCalls, 1);
    EXPECT_EQ(fake::globalClockSelf, static_cast<const void*>(rig->spaceMem.data()));
    EXPECT_FLOAT_EQ(rig->Claim(0, 0).progress, kGlobalDt);
}

TEST_F(CaptureVolumeUpdate, ClockSpaceClockDrivesProgressWhenPresent)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->Claim(0, 0).claimers = 1;
    rig->ci[0].claimingteam = 0;
    rig->Run();
    EXPECT_EQ(fake::globalClockCalls, 0);
    EXPECT_FLOAT_EQ(rig->Claim(0, 0).progress, kDt);
}

TEST_F(CaptureVolumeUpdate, LoopVisitsVolumesInIndexOrderOnly)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->Run();
    ASSERT_EQ(fake::claimCalls.size(), kVolumes);
    for (std::size_t i = 0; i < kVolumes; ++i) {
        EXPECT_EQ(fake::claimCalls[i].ci, static_cast<const void*>(&rig->ci[i]));
        EXPECT_EQ(fake::claimCalls[i].self, static_cast<const void*>(rig->vol()));
    }
}

TEST_F(CaptureVolumeUpdate, VolumeHandleUsesSparseIndexAndGeneration)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->Run();
    ASSERT_EQ(fake::claimCalls.size(), kVolumes);
    for (std::size_t i = 0; i < kVolumes; ++i) {
        EXPECT_EQ(fake::claimCalls[i].index, kSparse[i]);
        EXPECT_EQ(fake::claimCalls[i].generation, kGen[i]);
    }
}

TEST_F(CaptureVolumeUpdate, DisabledVolumeHasNoClaimUpdate)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[1].disabled = 1;
    rig->Run();
    ASSERT_EQ(fake::claimCalls.size(), kVolumes - 1);
    EXPECT_EQ(fake::claimCalls[0].ci, static_cast<const void*>(&rig->ci[0]));
    EXPECT_EQ(fake::claimCalls[1].ci, static_cast<const void*>(&rig->ci[kLastVolume]));
}

TEST_F(CaptureVolumeUpdate, DisabledResetClearsResetAndBroadcastsOnce)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].disabled = 1;
    rig->ci[0].reset = 1;
    rig->Run();
    EXPECT_EQ(rig->ci[0].reset, 0);
    EXPECT_EQ(rig->ci[0].dirty, 0);
    ASSERT_EQ(fake::bcasts.size(), 1u);
    EXPECT_EQ(fake::bcasts[0].msg.reset, 0);
    EXPECT_EQ(fake::bcasts[0].msg.disabled, 1);
}

TEST_F(CaptureVolumeUpdate, DisabledWithoutResetSendsNothing)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].disabled = 1;
    rig->Run();
    EXPECT_TRUE(fake::bcasts.empty());
    EXPECT_TRUE(fake::sends.empty());
}

TEST_F(CaptureVolumeUpdate, DisabledDirtyStillBroadcastsOnce)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].disabled = 1;
    rig->ci[0].dirty = 1;
    rig->Run();
    ASSERT_EQ(fake::bcasts.size(), 1u);
    EXPECT_EQ(rig->ci[0].dirty, 0);
}

// ---- claim start

TEST_F(CaptureVolumeUpdate, UnclaimedSoleClaimantStartsClaimForItsTeam)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->Claim(0, 0).claimers = 1;
    rig->Run();
    EXPECT_EQ(rig->ci[0].claimingteam, 0);
    ASSERT_GE(fake::sends.size(), 1u);
    EXPECT_EQ(fake::sends[0].event, kHashClaimBegin);
    EXPECT_EQ(fake::sends[0].flags, kFlagsServerEvent);
    EXPECT_EQ(fake::sends[0].self, static_cast<const void*>(rig->spaceMem.data()));
}

TEST_F(CaptureVolumeUpdate, SoleClaimantOfTeamOneStartsClaimForTeamOne)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->Claim(0, 1).claimers = 1;
    rig->Run();
    EXPECT_EQ(rig->ci[0].claimingteam, 1);
}

TEST_F(CaptureVolumeUpdate, PossessingTeamCannotStartItsOwnClaim)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].possession = 0;
    rig->Claim(0, 0).claimers = 1;
    rig->Run();
    EXPECT_EQ(rig->ci[0].claimingteam, kNoTeam);
    EXPECT_TRUE(fake::sends.empty());
}

TEST_F(CaptureVolumeUpdate, PossessingTeamZeroLetsTeamOneClaim)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].possession = 0;
    rig->Claim(0, 1).claimers = 1;
    rig->Run();
    EXPECT_EQ(rig->ci[0].claimingteam, 1);
}

TEST_F(CaptureVolumeUpdate, ContestedVolumeStartsNoClaim)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->Claim(0, 0).claimers = 1;
    rig->Claim(0, 1).claimers = 1;
    rig->Run();
    EXPECT_EQ(rig->ci[0].claimingteam, kNoTeam);
    EXPECT_TRUE(fake::sends.empty());
}

// ---- progress, capture, loss

TEST_F(CaptureVolumeUpdate, SoleClaimantAddsDtToProgressAndMarksDirty)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].claimingteam = 0;
    rig->Claim(0, 0).claimers = 1;
    rig->Claim(0, 0).progress = kProgressQuarter;
    rig->Run();
    EXPECT_FLOAT_EQ(rig->Claim(0, 0).progress, kProgressThreeEighths);
    EXPECT_EQ(rig->ci[0].claimingteam, 0);
    EXPECT_TRUE(fake::sends.empty());
    EXPECT_EQ(fake::bcasts.size(), 1u);
}

TEST_F(CaptureVolumeUpdate, ContestedClaimSubtractsDt)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].claimingteam = 0;
    rig->Claim(0, 0).claimers = 1;
    rig->Claim(0, 1).claimers = 1;
    rig->Claim(0, 0).progress = kProgressHalf;
    rig->Run();
    EXPECT_FLOAT_EQ(rig->Claim(0, 0).progress, kProgressThreeEighths);
    EXPECT_EQ(rig->ci[0].claimingteam, 0);
}

TEST_F(CaptureVolumeUpdate, ProgressReachingCaptureTimeCapturesVolume)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].claimingteam = 1;
    rig->Claim(0, 1).claimers = 1;
    rig->Claim(0, 1).progress = kProgressSevenEighths;   // + dt = 1.0, exactly the capture time
    rig->Run();
    EXPECT_EQ(rig->ci[0].possession, 1);
    EXPECT_EQ(rig->ci[0].claimingteam, kNoTeam);
    EXPECT_FLOAT_EQ(rig->Claim(0, 1).progress, 0.0f);
    ASSERT_GE(fake::sends.size(), 1u);
    EXPECT_EQ(fake::sends.back().event, kHashPossessionChanged);
}

TEST_F(CaptureVolumeUpdate, ProgressJustBelowCaptureTimeDoesNotCapture)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].claimingteam = 0;
    rig->Claim(0, 0).claimers = 1;
    rig->Claim(0, 0).progress = kProgressThreeQuarters;   // + dt = 0.875
    rig->Run();
    EXPECT_EQ(rig->ci[0].possession, kNoTeam);
    EXPECT_EQ(rig->ci[0].claimingteam, 0);
    EXPECT_TRUE(fake::sends.empty());
}

TEST_F(CaptureVolumeUpdate, ProgressAtZeroLosesClaimWithClaimLostEvent)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].claimingteam = 0;
    rig->Claim(0, 1).claimers = 1;   // both teams hold claimers: contested, so the progress drains by dt
    rig->Claim(0, 0).claimers = 1;
    rig->Claim(0, 0).progress = kProgressEighth;   // - dt = 0.0, not above zero: lost
    rig->Run();
    EXPECT_FLOAT_EQ(rig->Claim(0, 0).progress, 0.0f);
    EXPECT_EQ(rig->ci[0].claimingteam, kNoTeam);
    ASSERT_GE(fake::sends.size(), 1u);
    EXPECT_EQ(fake::sends.back().event, kHashClaimLost);
    EXPECT_EQ(rig->ci[0].possession, kNoTeam);
}

TEST_F(CaptureVolumeUpdate, DrainBelowZeroLosesClaimAndClampsProgress)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].claimingteam = 0;
    rig->Claim(0, 0).claimers = 1;
    rig->Claim(0, 1).claimers = 1;
    rig->Claim(0, 0).progress = kProgressSixteenth;   // - dt = -0.0625
    rig->Run();
    EXPECT_FLOAT_EQ(rig->Claim(0, 0).progress, 0.0f);
    EXPECT_EQ(rig->ci[0].claimingteam, kNoTeam);
    ASSERT_GE(fake::sends.size(), 1u);
    EXPECT_EQ(fake::sends.back().event, kHashClaimLost);
}

TEST_F(CaptureVolumeUpdate, TeamOneProgressIsItsOwnClaimSlot)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].claimingteam = 1;
    rig->Claim(0, 1).claimers = 1;
    rig->Claim(0, 1).progress = kProgressHalf;
    rig->Run();
    EXPECT_FLOAT_EQ(rig->Claim(0, 1).progress, kProgressFiveEighths);
    EXPECT_FLOAT_EQ(rig->Claim(0, 0).progress, 0.0f);
}

// ---- broadcast

TEST_F(CaptureVolumeUpdate, DirtyVolumeBroadcastCarriesItsFields)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[1].claimingteam = 0;
    rig->ci[1].possession = 1;
    rig->ci[1].dirty = 1;
    rig->Claim(1, 0).claimers = 1;
    rig->Run();
    ASSERT_GE(fake::bcasts.size(), 1u);
    const fake::BcastRec& b = fake::bcasts[0];
    EXPECT_EQ(b.self, static_cast<const void*>(rig->vol()->m_net));
    EXPECT_EQ(b.msg.gamespace, kGameSpaceId);
    EXPECT_EQ(b.msg.hvol.handle.index, kSparse[1]);
    EXPECT_EQ(b.msg.hvol.handle.generation, kGen[1]);
    EXPECT_EQ(b.msg.hvol.valid, 1u);
    EXPECT_EQ(b.msg.possession, 1);
    EXPECT_EQ(b.msg.claimingteam, 0);
    EXPECT_EQ(b.msg.reset, 0);
    EXPECT_EQ(b.msg.disabled, 0);
    EXPECT_EQ(b.data, rig->ci[1].claims.Get());
    EXPECT_EQ(b.size, kTeamSlots * sizeof(VolumeClaim));
    EXPECT_EQ(b.peer, kAllPeersValue);
    EXPECT_EQ(b.flags, kReliableValue);
}

TEST_F(CaptureVolumeUpdate, BroadcastSizeIsClaimCountTimesClaimSize)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].numclaims = 1;
    rig->ci[0].dirty = 1;
    rig->Run();
    ASSERT_EQ(fake::bcasts.size(), 1u);
    EXPECT_EQ(fake::bcasts[0].size, sizeof(VolumeClaim));
}

TEST_F(CaptureVolumeUpdate, EnabledVolumeBroadcastCarriesItsResetFlag)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].reset = 1;
    rig->ci[0].dirty = 1;
    rig->Run();
    ASSERT_EQ(fake::bcasts.size(), 1u);
    EXPECT_EQ(fake::bcasts[0].msg.reset, 1);
    EXPECT_EQ(rig->ci[0].reset, 1);
}

TEST_F(CaptureVolumeUpdate, CleanVolumeSendsNoUpdate)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->Run();
    EXPECT_TRUE(fake::bcasts.empty());
}

TEST_F(CaptureVolumeUpdate, DirtyFlagClearedAfterBroadcast)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[kLastVolume].dirty = 1;
    rig->Run();
    EXPECT_EQ(rig->ci[kLastVolume].dirty, 0);
    EXPECT_EQ(fake::bcasts.size(), 1u);
}

TEST_F(CaptureVolumeUpdate, ResetOnEnabledVolumeIsLeftAlone)
{
    // The reset flag is read only in the disabled branch: an enabled volume keeps it and sends nothing for it.
    rig->SetNetFlags(kNetFlagsBit1);
    rig->ci[0].reset = 1;
    rig->Run();
    EXPECT_EQ(rig->ci[0].reset, 1);
    EXPECT_TRUE(fake::bcasts.empty());
}

// ---- the team-side read: alignment, the player's slot, involume

TEST_F(CaptureVolumeUpdate, ClientReadsUserZeroActorAndTeamFromIt)
{
    rig->SetNetFlags(0);
    rig->Run();
    ASSERT_EQ(fake::userCalls.size(), 1u);
    EXPECT_EQ(fake::userCalls[0].user, 0);
    EXPECT_EQ(fake::userCalls[0].self, static_cast<const void*>(rig->vol()->m_net));
    ASSERT_EQ(fake::findCalls.size(), 1u);
    EXPECT_EQ(fake::findCalls[0].space, static_cast<const void*>(rig->spaceMem.data()));
    EXPECT_EQ(fake::findCalls[0].lo, kUserActorLo);
    EXPECT_EQ(fake::findCalls[0].hi, kUserActorHi);
}

TEST_F(CaptureVolumeUpdate, ClientWithNoLocalUserUsesDefaultActorAndNoUserCall)
{
    rig->SetNetFlags(0);
    rig->ci[0].disabled = 1;
    rig->ci[1].disabled = 1;
    rig->ci[kLastVolume].disabled = 1;
    rig->PutNoLocalUsers();
    rig->Run();
    EXPECT_TRUE(fake::userCalls.empty());
    ASSERT_EQ(fake::findCalls.size(), 1u);
    EXPECT_EQ(fake::findCalls[0].lo, UINT64_MAX);
    EXPECT_EQ(fake::findCalls[0].hi, 0x0000ffffffffffffULL);
}

TEST_F(CaptureVolumeUpdate, ClientInvalidTeamWarnsAndTouchesNothing)
{
    rig->SetNetFlags(0);
    fake::isValidRet = 0;
    rig->Run();
    ASSERT_EQ(fake::logs.size(), 1u);
    EXPECT_EQ(fake::logs[0].level, kWarningLevel);
    EXPECT_EQ(fake::logs[0].channel, 0u);
    EXPECT_EQ(fake::logs[0].text, std::string(kNoTeamText));
    EXPECT_TRUE(fake::sends.empty());
    EXPECT_TRUE(fake::bcasts.empty());
    EXPECT_EQ(rig->ci[0].involume, 0u);
}

TEST_F(CaptureVolumeUpdate, ClientTeamValidityIsTheComponentSlotWithItsHandle)
{
    rig->SetNetFlags(0);
    rig->Run();
    ASSERT_EQ(fake::validCalls.size(), 1u);
    EXPECT_EQ(fake::validCalls[0].cs, static_cast<const void*>(fake::teamCs));
    EXPECT_EQ(fake::validCalls[0].handle, kTeamHandleLow32);
}

TEST_F(CaptureVolumeUpdate, ClientTeamHandleIndexPastTheByteRange)
{
    rig->SetNetFlags(0);
    rig->ci[0].involume = 0;
    rig->Claim(0, 0).occupants = 1u << kPlayerSlot;
    rig->Run();
    EXPECT_EQ(rig->ci[0].involume, 1u);
    ASSERT_EQ(fake::sends.size(), 1u);
    EXPECT_EQ(fake::sends.back().event, kHashPlayerEntered);
}

TEST_F(CaptureVolumeUpdate, AlignmentBitsGiveTheTeamOrNone)
{
    struct Case {
        uint32_t alignment;
        uint16_t team;
    };
    const Case cases[] = {{kAlignTeam0, 0}, {kAlignTeam1, 1}, {kAlignBothTeams, 0}, {kAlignNone, kNoTeam}, {0, kNoTeam}, {kAlignNoTeamBit, kNoTeam}};
    for (const Case& c : cases) {
        SCOPED_TRACE(c.alignment);
        fake::Reset();
        Rig r;
        r.SetNetFlags(0);
        r.teamData[1].alignment = c.alignment;
        // The player is inside only the claim slot of the team the alignment names: the wrong slot reads no occupant.
        if (c.team != kNoTeam) {
            r.Claim(0, c.team).occupants = 1u << kPlayerSlot;
        } else {
            // No team: the body reads no claim, so occupants in both are the decoy a wrong team read would find.
            r.Claim(0, 0).occupants = 1u << kPlayerSlot;
            r.Claim(0, 1).occupants = 1u << kPlayerSlot;
        }
        r.Run();
        if (c.team == kNoTeam) {
            EXPECT_TRUE(fake::sends.empty());
            EXPECT_EQ(r.ci[0].involume, 0u);
        } else {
            EXPECT_EQ(r.ci[0].involume, 1u);
            ASSERT_EQ(fake::sends.size(), 1u);
            EXPECT_EQ(fake::sends[0].event, kHashPlayerEntered);
        }
    }
}

TEST_F(CaptureVolumeUpdate, PlayerSlotIsTheFiveBitsFromBitFive)
{
    rig->SetNetFlags(0);
    rig->Claim(1, 0).occupants = 1u << kPlayerSlot;   // only volume 1 holds the player
    rig->Run();
    EXPECT_EQ(rig->ci[0].involume, 0u);
    EXPECT_EQ(rig->ci[1].involume, 1u);
    EXPECT_EQ(rig->ci[kLastVolume].involume, 0u);
}

TEST_F(CaptureVolumeUpdate, OccupantOfTheOtherTeamDoesNotCount)
{
    rig->SetNetFlags(0);
    rig->Claim(0, 1).occupants = 1u << kPlayerSlot;   // the player's team is 0
    rig->Run();
    EXPECT_EQ(rig->ci[0].involume, 0u);
    EXPECT_TRUE(fake::sends.empty());
}

TEST_F(CaptureVolumeUpdate, EnteringFiresEnteredOnlyOncePerStay)
{
    rig->SetNetFlags(0);
    rig->Claim(0, 0).occupants = 1u << kPlayerSlot;
    rig->Run();
    rig->Run();
    ASSERT_EQ(fake::sends.size(), 1u);
    EXPECT_EQ(fake::sends[0].event, kHashPlayerEntered);
    EXPECT_EQ(fake::sends[0].flags, kFlagsServerEvent);
}

TEST_F(CaptureVolumeUpdate, LeavingFiresExited)
{
    rig->SetNetFlags(0);
    rig->ci[0].involume = 1;
    rig->Run();
    ASSERT_EQ(fake::sends.size(), 1u);
    EXPECT_EQ(fake::sends[0].event, kHashPlayerExited);
    EXPECT_EQ(rig->ci[0].involume, 0u);
}

TEST_F(CaptureVolumeUpdate, NotInsideAndNotBeforeFiresNothing)
{
    rig->SetNetFlags(0);
    rig->Run();
    EXPECT_TRUE(fake::sends.empty());
    EXPECT_EQ(rig->ci[0].involume, 0u);
}

TEST_F(CaptureVolumeUpdate, ClientDisabledVolumeIsSkipped)
{
    rig->SetNetFlags(0);
    rig->ci[0].disabled = 1;
    rig->Claim(0, 0).occupants = 1u << kPlayerSlot;
    rig->Run();
    EXPECT_TRUE(fake::sends.empty());
    EXPECT_EQ(rig->ci[0].involume, 0u);
}

TEST_F(CaptureVolumeUpdate, ClientNeverBroadcasts)
{
    rig->SetNetFlags(0);
    rig->ci[0].dirty = 1;
    rig->Run();
    EXPECT_TRUE(fake::bcasts.empty());
}

// ---- the Quest layout, one field at a time: the body reads each from the literal offset

TEST_F(CaptureVolumeUpdate, RecordFieldsAtTheLiteralQuestOffsets)
{
    // The claims pointer at 0x08 and the claim count at 0x38: a broadcast of the claims reads both from these bytes.
    alignas(std::uint64_t) unsigned char raw[kCiBytes] = {};
    void* claimsPtr = rig->claimMem.data();
    std::memcpy(raw + kCiClaimsOff, &claimsPtr, sizeof claimsPtr);
    uint64_t count = kRecordCount;
    std::memcpy(raw + kCiNumClaimsOff, &count, sizeof count);
    VolumeCI* c = reinterpret_cast<VolumeCI*>(raw);
    EXPECT_EQ(c->claims.m_data, claimsPtr);
    EXPECT_EQ(c->numclaims, 2u);
    uint16_t possession = 1;
    std::memcpy(raw + kCiPossessionOff, &possession, sizeof possession);
    uint16_t claiming = 0;
    std::memcpy(raw + kCiClaimingTeamOff, &claiming, sizeof claiming);
    float capture = kCaptureTime;
    std::memcpy(raw + kCiCaptureTimeOff, &capture, sizeof capture);
    uint32_t inside = 1;
    std::memcpy(raw + kCiInvolumeOff, &inside, sizeof inside);
    EXPECT_EQ(c->possession, 1);
    EXPECT_EQ(c->claimingteam, 0);
    EXPECT_FLOAT_EQ(c->capturetime, kCaptureTime);
    EXPECT_EQ(c->involume, 1u);
    EXPECT_EQ(static_cast<std::size_t>(kCiBytes), sizeof(VolumeCI));
    EXPECT_EQ(kClaimProgressOff, offsetof(VolumeClaim, progress));
    EXPECT_EQ(kClaimClaimersOff, offsetof(VolumeClaim, claimers));
}

TEST_F(CaptureVolumeUpdate, VolumeAndClockFieldsAtTheLiteralOffsets)
{
    EXPECT_FLOAT_EQ(*reinterpret_cast<float*>(rig->clockMem.data() + kClockTimeDeltaOff), kDt);
    EXPECT_EQ(*reinterpret_cast<uint64_t*>(rig->spaceMem.data() + kSpaceIdOff), kGameSpaceId);
    EXPECT_EQ(*reinterpret_cast<void* const*>(rig->volMem.data() + kVolDataOff), static_cast<void*>(rig->ci.data()));
    EXPECT_EQ(*reinterpret_cast<uint16_t*>(rig->volMem.data() + kVolCountOff), static_cast<uint16_t>(kVolumes));
}

TEST_F(CaptureVolumeUpdate, ComponentIdIsCalledThroughItsSlotForEachEvent)
{
    rig->SetNetFlags(kNetFlagsBit1);
    rig->Claim(0, 0).claimers = 1;
    rig->Run();
    ASSERT_GE(fake::idCalls.size(), 2u);
    EXPECT_EQ(fake::idCalls[0].index, kSparse[0]);
    EXPECT_EQ(fake::idCalls[0].generation, kGen[0]);
    EXPECT_EQ(fake::idCalls[0].self, static_cast<const void*>(rig->vol()));
    ASSERT_GE(fake::sends.size(), 1u);
    EXPECT_EQ(fake::sends[0].actor, kActorBase + kSparse[0]);
    EXPECT_EQ(fake::sends[0].component, kComponentBase + kGen[0]);
}

TEST_F(CaptureVolumeUpdate, SoleClaimantReadsTheRecordOfTheSparseSlotNotTheSparseIndex)
{
    // Volume 1's handle index is 0x101: a read through the index instead of the handle map gives decoy record 0x101,
    // which team 0 claims. The real record has no claimers, so volume 1 starts no claim.
    rig->SetNetFlags(kNetFlagsBit1);
    rig->Claim(1, 0).claimers = 0;
    rig->Run();
    EXPECT_EQ(rig->ci[1].claimingteam, kNoTeam);
    for (const fake::SendRec& s : fake::sends) {
        EXPECT_NE(s.event, kHashClaimBegin);
    }
}

TEST_F(CaptureVolumeUpdate, PlayerSlotUsesTheWholeFiveBitField)
{
    // Every value the five-bit slot field holds. A slot of 16 or more has no occupant bit in the u16 occupant word, so the
    // body finds no occupant for it. Pattern 0 sets only the slot's own bit (every bit when the slot is 16 or more, so a
    // mask that keeps only low bits finds one); pattern 1 sets every bit but the slot's own.
    for (uint16_t slot = 0; slot < kSlotFieldCount; ++slot) {
        for (int pattern = 0; pattern < kPatterns; ++pattern) {
            SCOPED_TRACE(::testing::Message() << "slot " << slot << " pattern " << pattern);
            fake::Reset();
            Rig r;
            Rig::PutWord(r.netMem.data(), kNetLocalUserBitsOff, static_cast<uint16_t>((slot << kLocalUserSlotShift) | kLocalUserNonSlotBit));
            const uint16_t own = slot < kOccupantBits ? static_cast<uint16_t>(1u << slot) : static_cast<uint16_t>(0);
            uint16_t occupants = kAllOccupantBits;
            if (pattern == 0) {
                occupants = slot < kOccupantBits ? own : static_cast<uint16_t>(kAllOccupantBits);
            } else {
                occupants = static_cast<uint16_t>(kAllOccupantBits & ~own);
            }
            r.Claim(0, 0).occupants = occupants;
            r.SetNetFlags(0);
            r.Run();
            const uint32_t expected = (pattern == 0 && slot < kOccupantBits) ? 1u : 0u;
            EXPECT_EQ(r.ci[0].involume, expected);
        }
    }
}

TEST_F(CaptureVolumeUpdate, ClientTeamHandleBitsAboveTheIndexAreNotPartOfIt)
{
    // The handle's bits 16..31 hold junk, and the entry a 32-bit read would index (team 1) holds no occupant: only the
    // 16-bit index (team 0) finds the player.
    rig->SetNetFlags(0);
    rig->Claim(0, 0).occupants = 1u << kPlayerSlot;
    rig->Run();
    EXPECT_EQ(rig->ci[0].involume, 1u);
    ASSERT_EQ(fake::validCalls.size(), 1u);
    EXPECT_EQ(fake::validCalls[0].handle, kTeamHandleLow32);
}

TEST_F(CaptureVolumeUpdate, NoLocalUserHasNoPlayerSlotSoBitZeroIsNotTheOccupant)
{
    // With no local user the slot is the body's sentinel 0xffff. The body shifts by it, which the C++ standard leaves
    // undefined; this case pins the result on x86-64, where the count is masked to 5 bits and the shifted bit is bit 31,
    // which the u16 occupant word cannot hold. Bit 0 is set so a sentinel read as slot 0 finds an occupant.
    rig->PutNoLocalUsers();
    rig->SetNetFlags(0);
    rig->Claim(0, 0).occupants = 1;
    rig->Run();
    EXPECT_EQ(rig->ci[0].involume, 0u);
}

TEST_F(CaptureVolumeUpdate, VtableCallsGoOnlyToTheNamedSlots)
{
    // Every other slot of both tables is a decoy that records its slot number. The server branch calls the ComponentID
    // slot (0x1e0) and the client branch the team's IsComponentValid slot (0x1d0); a call to any other slot is a named failure.
    rig->SetNetFlags(kNetFlagsBit1);
    rig->Claim(0, 0).claimers = 1;
    rig->Run();
    EXPECT_GE(fake::idCalls.size(), 1u);
    EXPECT_TRUE(fake::wrongSlotCalls.empty()) << "a call went to decoy slot " << (fake::wrongSlotCalls.empty() ? 0u : fake::wrongSlotCalls[0]);
    fake::wrongSlotCalls.clear();
    fake::validCalls.clear();
    rig->SetNetFlags(0);
    rig->Run();
    EXPECT_EQ(fake::validCalls.size(), 1u);
    EXPECT_TRUE(fake::wrongSlotCalls.empty()) << "a call went to decoy slot " << (fake::wrongSlotCalls.empty() ? 0u : fake::wrongSlotCalls[0]);
}

}  // namespace

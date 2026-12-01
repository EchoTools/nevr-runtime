package combatwiring

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// U5 (ADR 0050 section 4 row 6, ADR 0051 rule 1): a drone the server killed reaches the clients as nevr_combat_drone_killed on the
// game's broadcaster, through the PC combat edge, not as VeilNet's 'K' datagram. The drone observers, the edge and veilnet.cpp hook the
// game or link no host test binary, so these pin the wiring from the source: the death hook queues the kill on the edge, the drone's
// start asks the edge to carry the message with the observers' shut-down as its apply, the edge registers and drains from its frame
// and sends to the all-peers peer, and nothing of the drone is left in veilnet.cpp or combat_wiring.h.

const (
	combatEdge   = "src/runtime/combat/combat_edge.cpp"
	droneHeader  = "src/runtime/combat/drone.h"
	combatWiring     = "src/runtime/combat/combat_wiring.h"
	echovrHeader = "src/abi/echovr.h"
)

// raw reads a file with its comments kept.
func raw(t *testing.T, path string) string {
	t.Helper()
	b, err := os.ReadFile(filepath.Join(root(t), path))
	if err != nil {
		t.Fatal(err)
	}
	return string(b)
}

func TestTheDeathHookQueuesTheKillOnTheEdge(t *testing.T) {
	t.Parallel()
	src := code(t, droneObservers)
	fn := body(t, src, "void __fastcall DeathHook(")
	ordered(t, "DeathHook", fn, "if (!g_isServer) return;", "::nevr_combat_edge::QueueDroneKilled(index & kIndexMask);")
	if strings.Contains(src, "veilnet") {
		t.Errorf("%s still names veilnet outside its comments", droneObservers)
	}
	if strings.Contains(src, `#include "runtime/combat/combat_wiring.h"`) {
		t.Errorf("%s still includes combat_wiring.h", droneObservers)
	}
}

func TestTheDroneStartAsksTheEdgeToCarryTheMessage(t *testing.T) {
	t.Parallel()
	src := code(t, droneObservers)
	ordered(t, "Start", body(t, src, "nevr_combat::binding_follow_player_update::FrameWork Start(std::uintptr_t gameBase, bool isServer) {"),
		"::nevr_combat_edge::EnableDroneKilled(&ApplyKilled);", "InstallDeathRule(gameBase);")
	ordered(t, "ApplyKilled", body(t, src, "bool ApplyKilled(std::uint32_t drone) noexcept {"),
		"if (!Started()) return false;", "Killed(drone);", "return true;")
}

func TestTheEdgeRegistersAndDrainsFromItsFrame(t *testing.T) {
	t.Parallel()
	src := code(t, combatEdge)
	ordered(t, "OnFrame", body(t, src, "void OnFrame(bool isServer, bool isHeadless) {"),
		"host->Tick();", "detail::TickDroneKilled(owner);")
	ordered(t, "TickDroneKilled", body(t, src, "void TickDroneKilled(EdgeOwner& owner) {"),
		"if (owner.Host() == nullptr) return;",
		"if (!g_droneWanted) return;",
		"kills = g_droneQueue.Take();",
		"full = g_droneQueue.TakeDropped();",
		"reason=queue_full",
		"owner.InstallDroneKilled(apply)",
		"if (owner.DroneKilled() == nullptr) {",
		"g_droneRefused = true;",
		"messages->Tick();",
		"for (const std::uint32_t drone : kills) messages->Killed(drone);")
	// Every line the edge writes for drone_killed names its role (docs/reference/logs/nevr-combat.md).
	for _, line := range []string{"drone_killed dropped role=%s count=%llu", "drone_killed not wired role=%s", "drone_killed wired role=%s",
		"drone_killed dropped role=%s count=%zu"} {
		if !strings.Contains(src, line) {
			t.Errorf("%s: no %q", combatEdge, line)
		}
	}
	ordered(t, "InstallDroneKilled", body(t, src, "nevr_combat::HostStatus EdgeOwner::InstallDroneKilled("),
		"server_ ? nevr_drone_killed::Role::kServer : nevr_drone_killed::Role::kClient",
		"EchoVR::Peer_AllPeers, apply);",
		"droneKilled_->Install();",
		"if (status != nevr_combat::HostStatus::kOk && status != nevr_combat::HostStatus::kNotReady) droneKilled_.reset();")
	ordered(t, "QueueDroneKilled", body(t, src, "void QueueDroneKilled(std::uint32_t drone) {"),
		"std::lock_guard<std::mutex> guard(g_droneLock);", "g_droneQueue.Push(drone);")
	ordered(t, "EnableDroneKilled", body(t, src, "void EnableDroneKilled(DroneKilledMessages::ApplyFn apply) {"),
		"std::lock_guard<std::mutex> guard(g_droneLock);", "g_droneWanted = true;", "g_droneApply = apply;")
	// The listener goes before the host it points at.
	ordered(t, "Release", body(t, src, "void EdgeOwner::Release() {"), "droneKilled_.reset();", "host_.reset();")
}

// The all-peers peer the edge sends to is the game's: 0xFFFFFFFFFFFFFFFD, the word lobby_settings_relay.h records at echovr.exe
// 0x142025F28 (gameserver_callbacks.cpp static_asserts the two equal).
func TestTheAllPeersPeerIsTheGamesWord(t *testing.T) {
	t.Parallel()
	re := regexp.MustCompile(`const Peer Peer_AllPeers = (0x[0-9A-Fa-f]+);`)
	m := re.FindStringSubmatch(code(t, echovrHeader))
	if m == nil {
		t.Fatalf("%s has no Peer_AllPeers", echovrHeader)
	}
	if !strings.EqualFold(m[1], "0xFFFFFFFFFFFFFFFD") {
		t.Errorf("%s: Peer_AllPeers is %s, want 0xFFFFFFFFFFFFFFFD", echovrHeader, m[1])
	}
}

func TestNothingOfTheDroneIsLeftInVeilnetOrCatLinks(t *testing.T) {
	t.Parallel()
	vn := code(t, veilnet)
	for _, gone := range []string{"VeilNet_DroneKilled", "DroneKilled(", "drone::Killed", "drone::Started", `#include "runtime/combat/drone.h"`, "'K', id"} {
		if strings.Contains(vn, gone) {
			t.Errorf("%s still has %q", veilnet, gone)
		}
	}
	links := code(t, combatWiring)
	for _, gone := range []string{"DroneKilled", "bool Started();"} {
		if strings.Contains(links, gone) {
			t.Errorf("%s still declares %q", combatWiring, gone)
		}
	}
	if strings.Contains(strings.ToLower(raw(t, droneHeader)), "veilnet") {
		t.Errorf("%s still names VeilNet", droneHeader)
	}
}

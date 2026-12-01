#pragma once

// The payload's facts as the rules path reads them (docs/adr/0050-combat-message-schema.md sections 4 and 5): the `rules`
// body's payloadMap and drivingToCheckpoint fields, and whether a PAUSE waits for a checkpoint (the decision the server
// applies; the state's pauseQueued is its own output, not this input). They are a value, not a decision: VeilNet's payload
// state produces them (runtime/combat/veilnet.cpp), and the match-control binding's Sources.payload hands them to the core
// (runtime/combat/bindings/match_control_messages.cpp). Pure: std only.

namespace nevr_combat::match_control {

/// What the rules path needs of the payload, and nothing else.
struct PayloadFacts {
  bool map = false;                  // the match is on a payload map
  bool waitsForCheckpoint = false;   // a pause on it waits for the next checkpoint (payload_speed::PauseWaitsForCheckpoint)
  bool drivingToCheckpoint = false;  // the server is driving the payload to a checkpoint
};

}  // namespace nevr_combat::match_control

#pragma once

// The input filters a caller sets on the game's ovr_GetInputState wrapper (S56b): an ordered list, each filter takes the
// input state the call filled, and a filter runs only when the call succeeded (ovrResult >= 0). Pure: no game memory, no
// log and no lock. The hook (runtime/patch/input_filter_hook.h) owns the one list and takes the lock around it.

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>

namespace nevr_input {

/// sizeof(ovrInputState): the wrapper's own memset length (LEA R8D,[R9+0x78] in the wrapper, echovr.exe 0x141366220).
inline constexpr std::size_t kInputStateBytes = 0x78;
/// IndexTriggerRaw's offset: the game's per-hand loop reads it (fcn.14072eb50, FINDING-S56a).
inline constexpr std::size_t kIndexTriggerRawOffset = 0x54;
/// The most filters the list holds. A fixed array, so a call that runs the list never allocates.
inline constexpr std::size_t kMaxInputFilters = 8;
/// The id Register returns when it refuses a filter, and that no registered filter has.
inline constexpr unsigned kNoFilterId = 0;
/// The index ApplyResult names when no filter threw: one past the last index the list can hold.
inline constexpr std::size_t kNoFilterIndex = kMaxInputFilters;
/// An ovrResult at or above this is a success; a negative one is a failure (the empty-slot path returns 0xfffffc14).
inline constexpr int kOvrResultFloor = 0;

/// The hands every per-hand member of ovrInputState holds, left then right: the SDK's ovrHand_Count, and the game's per-hand
/// loop over IndexTriggerRaw (fcn.14072eb50, FINDING-S56a) reads the two.
inline constexpr std::size_t kHandCount = 2;

struct Vector2f {
  float x;
  float y;
};

/// ovrInputState, the OVR SDK 1.x layout. The size is FACT (the wrapper's memset) and so is the offset of indexTriggerRaw
/// (the game reads it). The other offsets are INFERENCE from the SDK's header and the offsets the ported module used; the
/// static_asserts below tie the size and the one read offset to the file.
struct OvrInputState {
  double timeInSeconds;                       // +0x00
  std::uint32_t buttons;                      // +0x08
  std::uint32_t touches;                      // +0x0c
  float indexTrigger[kHandCount];             // +0x10
  float handTrigger[kHandCount];              // +0x18
  Vector2f thumbstick[kHandCount];            // +0x20
  std::uint32_t controllerType;               // +0x30
  float indexTriggerNoDeadzone[kHandCount];   // +0x34
  float handTriggerNoDeadzone[kHandCount];    // +0x3c
  Vector2f thumbstickNoDeadzone[kHandCount];  // +0x44
  float indexTriggerRaw[kHandCount];          // +0x54
  float handTriggerRaw[kHandCount];           // +0x5c
  Vector2f thumbstickRaw[kHandCount];         // +0x64
};
static_assert(sizeof(OvrInputState) == kInputStateBytes, "ovrInputState is 0x78 bytes: the wrapper's memset length");
static_assert(offsetof(OvrInputState, indexTriggerRaw) == kIndexTriggerRawOffset,
              "IndexTriggerRaw is at +0x54: the game's per-hand loop reads that offset");

/// A filter. It changes the state of the call it is given; it does not own the state. It runs inside the game's input
/// call, so it must not throw: a std::exception it throws anyway is caught by Apply (the filter's change to that state may
/// be partial, the filters after it still run, and the game's result is unchanged). An exception of a type not derived
/// from std::exception is not caught (the C++ addendum forbids catch(...)) and unwinds into the game's frame.
using InputFilter = void (*)(OvrInputState& state);

/// What one Apply did: how many filters it called, how many of them threw a std::exception, and the index of the first
/// that threw (kNoFilterIndex when none did).
struct ApplyResult {
  std::size_t ran = 0;
  std::size_t threw = 0;
  std::size_t firstThrowIndex = kNoFilterIndex;
};

/// True when the filters run for this call: the call succeeded and it filled a state.
inline bool ShouldFilter(int ovrResult, const OvrInputState* state) noexcept {
  return ovrResult >= kOvrResultFloor && state != nullptr;
}

/// The ordered list. Register appends and returns the filter's id (kNoFilterId when the filter is null or the list is
/// full); Unregister removes one id and keeps the order of the rest; Apply runs the list in registration order, catches a
/// std::exception a filter throws and goes on with the next filter, and says what ran and what threw.
class InputFilterList {
 public:
  unsigned Register(InputFilter filter) {
    if (filter == nullptr || count_ >= kMaxInputFilters) return kNoFilterId;
    entries_[count_] = Entry{nextId_, filter};
    ++count_;
    return nextId_++;
  }

  bool Unregister(unsigned id) {
    for (std::size_t i = 0; i < count_; ++i) {
      if (entries_[i].id != id) continue;
      for (std::size_t j = i + 1; j < count_; ++j) entries_[j - 1] = entries_[j];
      --count_;
      return true;
    }
    return false;
  }

  ApplyResult Apply(OvrInputState& state) const {
    ApplyResult result;
    for (std::size_t i = 0; i < count_; ++i) {
      ++result.ran;
      try {
        entries_[i].filter(state);
      } catch (const std::exception&) {
        if (result.threw == 0) result.firstThrowIndex = i;
        ++result.threw;
      }
    }
    return result;
  }

  std::size_t Count() const { return count_; }

 private:
  struct Entry {
    unsigned id = kNoFilterId;
    InputFilter filter = nullptr;
  };
  std::array<Entry, kMaxInputFilters> entries_{};
  std::size_t count_ = 0;
  unsigned nextId_ = 1;
};

}  // namespace nevr_input

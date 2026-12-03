// PC binding of the drone's enable-component deferral (src/combat/drone/deferred_enable_component.cpp, ReVault node 100895212,
// reconstructed, grade M). Step A of the drone cutover: the body is compiled into nevr_runtime and nothing installs it. The
// switch that installs it is step B, behind combat.drone. Its departures from the stock are listed in the body's header.
// ADR 0050 section 10: the binding includes the prelude first, then the body inside a namespace of its own.
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/pipeline_prelude.h"

namespace nevr_combat::binding_deferred_enable_component {
#include "combat/drone/deferred_enable_component.cpp"
}  // namespace nevr_combat::binding_deferred_enable_component

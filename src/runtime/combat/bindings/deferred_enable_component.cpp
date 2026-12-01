// PC binding of the drone's enable-component deferral (src/combat/drone/deferred_enable_component.cpp). The body is not
// checker-proven, and no checker ACCEPT covers it in this tree. Step A of the drone cutover: the body is compiled into nevr_runtime under
// a recorded departure (the commit's Decisions section) and nothing installs it. The switch that installs it is step B, behind
// combat.drone. ADR 0050 section 10: the binding includes the prelude first, then the body inside a namespace of its own.
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/pipeline_prelude.h"

namespace nevr_combat::binding_deferred_enable_component {
#include "combat/drone/deferred_enable_component.cpp"
}  // namespace nevr_combat::binding_deferred_enable_component

// PC binding of the drone's death body (src/combat/drone/emit_on_death.cpp). The body is not checker-proven; its basis is the
// ProcessDamageServer ACCEPT that covers its inlined copies (the body's header). Step A of the drone cutover: the body is compiled into
// nevr_runtime under a recorded departure (the commit's Decisions section) and nothing installs it. The switch that installs it is step B, behind combat.drone.
// ADR 0050 section 10: the binding includes the prelude first, then the body inside a namespace of its own.
#include <cstddef>
#include <cstdint>

#include "combat/pipeline_prelude.h"

namespace nevr_combat::binding_emit_on_death {
#include "combat/drone/emit_on_death.cpp"
}  // namespace nevr_combat::binding_emit_on_death

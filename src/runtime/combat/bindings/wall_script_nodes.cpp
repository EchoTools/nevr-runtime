// PC binding of the UMBRAL VEIL wall's two stock node bodies (src/runtime/combat/wall_script_nodes.h): ShowModelNodeEvaluate
// (FUN_180006D30, the show node) and EnableComponentNodeEvaluate (FUN_180007190, the physics node) of ac4e9374a146d3a4.
// UNPROVEN: no equivalence checker has compared these bodies with the stock code (#2760). This is a recorded departure from
// ADR 0050 section 10 under ADR 0051 rule 5 (the commit's Decisions section). Inert: no script row names their RVAs and nothing
// calls them, so no wall behaves differently. The show and physics sites stay NOT DONE (KNOWN-WRONG #2760).
#include "combat/pipeline_prelude.h"

#include <cstddef>
#include <cstdint>

namespace binding_wall_script_nodes {
#include "runtime/combat/wall_script_nodes.h"
}  // namespace binding_wall_script_nodes

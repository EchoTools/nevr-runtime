<!-- moved from ADR 0050, lines 344-362 (Q3): Binding procedure: include order, namespace wrapper, code block, prelude -->
**Linking an imported body into the PC runtime.** An imported body is compiled into `nevr_runtime` only through a PC binding
translation unit under `src/runtime/combat/`. The binding includes, at global scope and in this order, the standard headers
the body needs and `combat/pipeline_prelude.h`; then it includes the body's source inside a namespace named for that one body:

```cpp
#include <cstdint>
#include <cstddef>
#include "combat/pipeline_prelude.h"
namespace binding_heal_bubble_update {
#include "combat/medigun/cr15_net_heal_bubble_cs_update.cpp"
// the body's externs, defined here, in the same namespace
}
```

The prelude is `#pragma once` and defines its typedefs and helpers at global scope. Included inside a body's namespace, it would
reach only the first body that pulled it in, so the binding includes it before any namespace opens; a body's own quoted include
of it then does nothing. The GetWeaponSlot body quotes it at its top. The binding's target puts `src/combat` on its include path
for that quoted include.

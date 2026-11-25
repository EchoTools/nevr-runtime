// The PC binding of EquipInit (seam S52, B1, #2876): the port's observer, src/combat/equipment/equip_init.cpp, is compiled into
// nevr_runtime as the one owner of the game's EquipInit at 0xCF5E60 (ADR 0039). veilnet.cpp's HookClassicSlots installs it.
// nevr_runtime_binding lists a source from this directory only, so this translation unit includes the observer's source whole.
#include "combat/equipment/equip_init.cpp"

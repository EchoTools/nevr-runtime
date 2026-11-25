# The combat tests the host build (`just test-native-unit`, the NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt) does not build.
# Every src/combat/**/tests/*_test.cpp is built there unless it is listed here. One entry per test: "<file stem>|<reason>", the reason
# in words, with the first compile or link error's key words. A reason holds no ';' and no '|'.
set(NEVR_NATIVE_UNIT_EXCLUSIONS
  "combat_host_windows_test|needs the Windows edge (combat_host_windows.cpp, <windows.h> and the plugin ABI's broadcast calls); not host-compilable"
  "item_use_relay_binding_test|needs the PC edge (nevr_combat, combat_host_windows.cpp, <winsock2.h>); not host-compilable"
  "loc_script_binding_test|a Windows-only binding test (runtime/combat/bindings/loc_script.cpp includes <windows.h>), not host-compilable, runs under Wine (just test-auth-unit) and passed in the quick check"
  "equip_init_test|needs the PC binding of EquipInit (equip_init.cpp, <windows.h>, MinHook and the runtime's hook manager) on a fake image; not host-compilable"
  "match_control_messages_binding_test|includes the PC binding (match_control_messages.cpp) that calls the Windows edge (combat_host_windows.h, nevr_combat) and includes <winsock2.h> and <windows.h>, winsock2.h: No such file or directory on the host compiler, not host-compilable"
)

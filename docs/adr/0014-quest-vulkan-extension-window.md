---
# atwd read contract
read: whole
read_via: cat docs/adr/0014-quest-vulkan-extension-window.md
audience: all
areas: [render, quest-hooks]
summary: If the driver lists over 128, GOT hooks move required device extensions into the part the game reads; unseen on Quest 3.
---

# ADR 0014: the device extensions the game requires stay inside the list it reads

Status: accepted, implemented (`src/quest/sentinel/vk_ext_window.{h,cpp}`, #868, #869). On in every Quest build, with no feature flag; where the driver's list fits the game's buffer it changes nothing. Not yet observed on a Quest 3: the Prediction is what the first headset run must show.

libr15 checks the device extensions it needs before it creates the Vulkan device: `vkEnumerateDeviceExtensionProperties` for the count, clamps it to 128 entries (disassembly `0x19ddaa4`-`0x19ddab0`; records are `VkExtensionProperties`, stride 0x104), calls again with the clamped count, and compares only the entries the driver returned, `VK_KHR_swapchain` first. A driver with more than 128 device extensions answers the second call with `VK_INCOMPLETE` and its first 128; a required name past index 127 is not seen, the game logs 'Required extension VK_KHR_swapchain does not exist' and creates a device without it.

Measured on a Quest 3 (Adreno 740): 137 device extensions, `VK_KHR_swapchain` at index 134; the game's call returns count 128, result 5, without the name. The Quest 2 driver's list is shorter than 128 and is not affected.

libr15 imports no `vk*` function: `vkGetInstanceProcAddr` comes from `CSysModule::FindMethod` (disassembly `0x19dcaa4`, `JUMP_SLOT 0x36db9f8`) and every other Vulkan function through it. It passes no layers (`enabledLayerCount` is 0 for instance and device). The VrApi device list (`vrapi_GetDeviceExtensionsVulkan`, `JUMP_SLOT 0x36dd440`) is read after the enumeration and its names join the required set.

Decision: two GOT hooks, installed in every build. The `FindMethod` hook returns a wrapper for `vkGetInstanceProcAddr`; that wrapper returns a wrapper for `vkEnumerateDeviceExtensionProperties` and, when a component has registered a device-function request (`RequestDeviceFunction`, ADR 0039; the texel-buffer guard does, e51acb31c, #1737), a wrapper for `vkGetDeviceProcAddr` that answers a requested name with the requester's wrapper and every other name with the driver's; every other name, in either, is the platform's own answer. The `vrapi_GetDeviceExtensionsVulkan` hook passes every call through; it exists so the wrapper holds the real function.

The enumerate wrapper returns the driver's result and count unchanged. Only the game's buffer call can differ: no layer name, a buffer, result `VK_INCOMPLETE`, the game's count returned in full, at most 256. For it the wrapper asks the driver for its whole list (at most 512 entries) and reads the VrApi list. When a required name sits at or past the game's buffer size it overwrites the game's buffer: required names first, in driver order, then the others in driver order. Required names: those libr15 checks (`VK_KHR_swapchain`, `VK_KHR_external_memory`, `VK_KHR_external_semaphore`, `VK_KHR_maintenance1`, `VK_KHR_relaxed_block_layout`, `VK_KHR_multiview`, `VK_EXT_fragment_density_map`) and the VrApi list. The result stays 5, the count stays 128 and the count query still reports the driver's total: the game sees a longer list than it can read, as before, with its names inside the part it reads. A list that fits, a layer-specific call, a count query, a driver error, a changed count and a call that arrives while another is being decided are the driver's answer byte for byte. VrApi is called only when the buffer call returned `VK_INCOMPLETE`, so a headset whose list fits never reaches it.

Each buffer call logs one `vk_ext_window` line (the first 16): action (`reordered`, `unchanged`, `passthrough`), reason, counts, driver total, required names present and outside, where `VK_KHR_swapchain` sat before and after, and the VrApi result. `vk_ext_window_install` reports the install.

Prediction (written before a headset run). Quest 3: `vk_ext_window_install` `result=installed`; one `vk_ext_window` line `action=reordered reason=required_names_past_game_buffer count_in=128 count_out=128 result=5 driver_total=137 required_outside=1 swapchain_before=134` with `swapchain_after` below 12; no 'Required extension VK_KHR_swapchain does not exist' line; the game creates its device and reaches the main menu with a rendered frame. Quest 2: the same install line and one line `action=passthrough reason=complete`.

Proven wrong by: the 'does not exist' line for any name after a `reordered` line (a required name the wrapper did not know); a different failure after the device is created (the swapchain is a separate step); no `vk_ext_window` line (the game does not reach the function through `FindMethod`); the game stopping before the first `vk_ext_window` line.

Not claimed: that the Quest 3 then renders (the extension check is one step between library load and first frame). Not examined: whether a log callback of the game ends the process on the error-level line; `NWriteLog::WriteLogV` (disassembly `0x1088720`) only picks the `[ERROR] ` prefix and the Android log priority for level 8, and the registered callbacks (`CLoggingData::ExecuteAllCallbacks`) are not read.

<!-- moved from ADR 0052, lines 244-256 (Q3): display GPU identity and device-node permission measurements -->
### Renderer on the display GPU (read-only checks)

The watched run renders on the GPU that drives the display: a requirement of the watch mode. Facts, read on this
machine without changing anything of his session:
- The display GPU is an NVIDIA GeForce RTX 3070 at PCI `0000:09:00.0` (`nvidia-smi` index 0, driver 615.78.08). Its DRM node
  is `card1` (`boot_vga=1`, the connected output is `card1-DP-3`). Its render node is `/dev/dri/renderD128`
  (`/sys/class/drm/renderD128/device` resolves to `0000:09:00.0`).
- A second card, a GTX 1060 at `03:00.0`, is bound to `vfio-pci` and has no DRM node. The harness does not use it.
- nevr-build can open `/dev/dri/renderD128` read and write (`crw-rw-rw-`), and `/dev/nvidia0`, `/dev/nvidiactl`,
  `/dev/nvidia-modeset` and `/dev/nvidia-uvm` are world-writable. It cannot open `/dev/dri/card1` (`root:video` with an ACL;
  nevr-build is not in `video`), so it cannot take the display's modesetting node.
- Consequence: a display server that drives the GPU's outputs (Xorg on `card1`, or a compositor that modesets it) needs the
  `video` group or root. A headless compositor on the render node does not; that is the path to try first.

<!-- moved from ADR 0052, lines 259-264 (Q3): planned renderer selection and what is unmeasured; unbuilt plan -->
- Planned selection, not built or measured: the headless compositor takes its renderer and device from `renderD128` (wlroots
  `WLR_RENDERER` and `WLR_DRM_DEVICES`), and the game under Wine takes the same card through Vulkan device selection by PCI
  bus (`0000:09:00.0`) on the NVIDIA ICD.
- Not measured yet: the game's frame rate on this device, whether `wayvnc` serves the headless output, and whether Wine's
  Vulkan path reaches the NVIDIA ICD as nevr-build. The first measurement is the M2 run's, on Xvfb (software).

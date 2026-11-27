<!-- moved from ADR 0052, lines 319-329 (Q3): measured template versus fresh-prefix differences; evidence -->
Measured against a fresh `wineboot -i` prefix made by the host's wine-11.21 (the diff summary is not committed):
- The D3D DLLs (`dxgi`, `d3d11`, `d3d12`, `d3d12core`) are byte-size identical in both. `user.reg` has a `DllOverrides` section
  with no values, so no DLL is overridden.
- The template has 28 system DLLs a fresh prefix lacks, mostly legacy runtimes (`msvcr70`, `msvcr71`, `msvcrt20`, `msvcrt40`,
  `msvcrtd`, `d3d8`, `dplay`, `unicows` and others).
- `system.reg` has 1,297 keys the fresh prefix lacks (878 under `System\ControlSet001`, 224 under `Software\Classes`, 194 under
  `Software\Microsoft`). The fresh prefix has 13 keys the template lacks (Wine's own bus enumerations).
- `system.reg` holds 123 certificate blobs in the system certificate stores; the fresh prefix holds none.
- `user.reg` has twelve empty certificate-store keys (four stores, each with Certificates, CRLs and CTLs subkeys) and the game's
  crash-reporter state, which the fresh prefix lacks.

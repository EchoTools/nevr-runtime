---
# atwd read contract
read: whole
read_via: cat docs/adr/0005-cosmetics-cdn-format.md
audience: all
areas: [pc-cdn-content]
summary: Superseded by ADR 0045; cosmetics were to ship as .evrp packages listed in a JSON manifest on a CDN.
---

# ADR 0005: Cosmetics arrive as `.evrp` packages listed in a JSON manifest on a CDN

Status: superseded by docs/adr/0045-cdn-texture-delivery.md; nothing in the tree implements it (ADR 0045 rejects extending the `.evrp` packages). Game version the format targeted: 34.4.631547.1, the PC build: the shipped `echovr.exe` (md5 `c2d5261e20eb193a8f08589d1bacaad5`) contains the strings `Build: goldmaster 631547` and `RAD_Version: goldmaster631547` (it has no PE version resource). The Quest build version is not recorded.

Superseded decision: cosmetic assets were to be distributed as `.evrp` files (a flat binary format invented for this project) listed in a JSON manifest under `https://r2.echo.taxi/v1/`. The layout, manifest schema and validation rules are not kept: ADR 0045 supersedes the manifest and rejects extending `.evrp`.

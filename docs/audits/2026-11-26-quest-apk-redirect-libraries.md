<!-- moved from ADR 0049, lines 51-60 (Q3): APK measurement table; evidence behind test fixtures -->
| APK | sha256 | variant stamp | holds the 9-hash table | `lib<h>_q15t.so` present | `lib<16hex>.so` |
| --- | --- | --- | --- | --- | --- |
| released `nevr-runtime-v6.17.0-quest.apk` | `25958945b8ab…a7d3db` | empty | no file (only the sentinel names the tail) | 0 of 9 | 572 |
| a hook-profile build of v6.17.0 (`r15_nevr-hook-profile-v6.17.0.apk`) | `aaa06d188992…7c9e41` | `combat` | `libq15t.so` at file offset 0x12fd0 | 0 of 9 | 465 |

(ran: `unzip -Z1` per APK; a byte search for the nine little-endian u64s in every non-script `.so`; `strings` of
`libnevr_build_variant.so`.) The released APK registers nothing, so it needs no redirect library; the hook-profile APK
registers nine and carries none. The released one also carries 107 script libraries that the 465-library one lacks, among
them `lib94ba7ca39fc97e1a.so`, the NEUTRON script of the PC case.

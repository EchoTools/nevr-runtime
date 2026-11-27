<!-- moved from ADR 0019, lines 476-476 (Q3): P2 test row; looked up at headset run -->
| P2 | `dlopen` of the shipped plugin object at moment (b) returns a handle, and its `NevrPluginGetInfo` returns the name in the manifest. | `dlopen` fails, or the name differs. | S1 |

<!-- moved from ADR 0019, lines 478-478 (Q3): P4 test row; looked up at headset run -->
| P4 | A plugin whose build-ID list omits the running build is refused before init, with one `plugin_load` line naming `build_id_unsupported`, and the game reaches the main menu. | The plugin's init runs; or the game does not reach the main menu. | S1 |

<!-- moved from ADR 0019, lines 481-481 (Q3): P7 test row; looked up at headset run -->
| P7 | A `SwapWord` on a RELRO word of the pinned build: the read-back equals the new word, and the protection after the call is read-only. | Read-back differs, or the page stays writable. | S3 (headset) |

<!-- moved from ADR 0019, lines 483-483 (Q3): P9 test row; looked up at headset run -->
| P9 | Every plan entry (loaded, refused, disabled, not started) has exactly one `plugin_load` record. | A plan entry with no record, or two. | S1 |

<!-- moved from ADR 0019, lines 485-487 (Q3): P11 to P13 test rows; looked up at headset run -->
| P11 | `SafeRead` of an unmapped address returns an error status and the process stays alive. | The process dies, or the read returns data for an unmapped address. | S4 |
| P12 | After repack, the plugin object is listed in `lib/arm64-v8a` of the signed APK and the APK signature verifies. An APK re-signed with another key is refused as an update of the installed app. | The object is missing from the signed APK, verification fails, or the re-signed APK installs over the existing app. | S1 |
| P13 | A PC-built DLL in the `plugins:` list is refused on Quest with `machine_type` (not AArch64 ELF), and the game still starts. | The DLL loads or the game does not start. | S1 |

<!-- moved from ADR 0019, lines 490-492 (Q3): Sign-off order of a headset run is a procedure -->
**Sign-off order for a headset run.** P1, P12, P13 and P14 first (packaging and refusal, cheapest to read), then P10 and P2
(load paths), then P8 and P9, then P4 and P5 (the refusal and registry logic on the device), then P3, P7 and P11.

<!-- moved from ADR 0017, lines 103-106 (Q3): Record of where entry_max_length was searched; looked up when doing the measurement -->
    What was tried: `entry_max_length` and `entry_min_length` occur only in the entry page's script
    (`c9cb2299a1b7abe7.dll` and its Quest twin; 2 hits in 1,041 of 1,041 binaries). The script copies them from the
    instance's variable table into int32 slots (`FUN_1800026a0`, `+0x28` and `+0x2c`; set through
    `script_set_variable` on the Quest twin) and holds no literal, so the values are level-resource data that code

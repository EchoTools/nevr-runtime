<!-- moved from ADR 0021, lines 154-162 (Q3): measurement: readelf and strings evidence that no reader of the end symbols exists -->
- no relocation in libr15 names any of the six, and none of the four libraries (`libr15.so`, `libpnsovr.so`,
  `libpnsradmatchmaking.so`, `lib7f2363b8976491aa.so`) has an undefined reference to one;
- each name occurs once as a string in libr15 (its `.dynstr` entry; `_bss_end__` is the tail of `__bss_end__`'s), so no literal
  `dlsym` argument names one (libr15 imports `dlsym`; a name built at run time is not excluded by this);
- no file under `src/` or `tools/` names one (`git grep` for the six).
A reader that took `_end` as the first free address would see the slots as free, and no such reader exists in these four
libraries; the patcher's report lists the six values unchanged so a future reader is a visible change. Pinned test: the
patched file's six symbol values equal the stock file's (test 5 below).

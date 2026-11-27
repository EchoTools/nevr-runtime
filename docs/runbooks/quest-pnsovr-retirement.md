<!-- moved from ADR 0026, lines 179-182 (Q3): checklist of code and tools retired in step 3 -->
3. **Retire what lived on pnsovr** (#1222), in the same PR as the headset run that shows step 1 logging in: the login hook and
   rewrite on libpnsovr (`login_hook.cpp`, the libpnsovr half of `login_rewrite.h`), the login prerequisites and their
   `ovr_*` stand-ins (#1183, `login_prerequisites*`, `login_standin.h`, the `prereq_*` counters), the entitlement-related
   stand-ins (#411), `game_login_failures.h`'s libpnsovr sites, `post_load.cpp`'s `libpnsovr_loaded` line (it becomes a

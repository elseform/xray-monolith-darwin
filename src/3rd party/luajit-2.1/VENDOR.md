# Vendored LuaJIT 2.1

- Upstream: https://github.com/LuaJIT/LuaJIT, branch `v2.1`
- Commit: `c6ffc141a8762b41703f9287d63d93622a13dd8f` (2026-09-08)
- Imported: `src/`, `dynasm/`, `COPYRIGHT`, `Makefile`; `.relver` holds the
  commit timestamp that `git describe` would supply to `luajit.h` generation.
- Local changes: Darwin path normalization (`lj_nativepath.h` and its file/module
  call sites); native adaptations of Monolith 2026.10.11's `jit.util.gcstat()` and
  profiling callback-error/timer-stop hardening (native port). native port Lua profile capture: on macOS `jit.profile` uses the
  wall-clock timer thread (`LJ_PROFILE_PTHREAD`, `lj_arch.h`) instead of `SIGPROF`;
  samples taken while the host runs outside any Lua call report vmstate `H`; and
  `luaJIT_profile_request` (`lj_profile.c`) asks for one untimed sample. The GC counter does not
  change VM structure layout. Upstream already carries the `lua_getinfo`
  non-function guard that the Windows `luajit-2` fork patched.
  `luaJIT_xr_cframe` (`lj_api.c`) exposes the running coroutine's C frame for
  luabind's Busy Hands fault guard.
- Not ported from `../luajit-2` (Windows only or profiler-only): the `xr_alloc`
  low-address allocator (GC64 does not need it), and the `jit.allocprof`
  allocation profiler. `jit.profile` is native in 2.1.
- Used only by the macOS ARM64 build; Windows continues to use `../luajit-2`.

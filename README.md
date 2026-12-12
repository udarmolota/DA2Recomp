# DA2Recomp

A static recompilation of **Dragon Age II** (Xbox 360, title 4541090B) for Android (ARM64,
through the [XDroid360](https://github.com/udarmolota/XDroid360) launcher) and the PC. The
game's PowerPC code is translated to C++ with XenonRecomp and compiled for the host. The
runtime (kernel, XAM, audio, GPU front end) comes from
[ME1Recomp](https://github.com/udarmolota/ME1Recomp) and
[SoDRecomp](https://github.com/udarmolota/SoDRecomp), which are based on
[DAORecomp](https://github.com/96dot/Dragon-Age-Origins-Recomp) (Dragon Age: Origins, the same
BioWare Eclipse engine).

**This repository holds no game code or data.** The game is the player's own copy: the disc's
`default.xex` is recompiled on the player's machine, and the code XenonRecomp generates from it
is never committed.

## Status

Early work.
- XenonRecomp translates the whole executable: 50,410 functions, 262 jump tables, no
  unrecognized instructions, no warnings, with the XDroid360 games' shared recompiler patch alone.
- The runtime is ME1Recomp's with Dragon Age II's identity. Mass Effect's game hooks (by address)
  are off until Dragon Age II's counterparts are found. It has not been built or run yet.
- The supported program is the European disc's `default.xex` (media 01433671, XEX version 3),
  SHA-256 `e6c1db50099e8e29691b17e2e1a0af0a7e5995d36847b78b808a70f1fb36c54c`. Another edition's
  `default.xex` is a different program and needs its own configuration.

## What is here

| Path | What |
|---|---|
| `DA2Recomp/` | the runtime: kernel, XAM, audio, the GPU front end, settings, the PC launcher |
| `android/` | the Android runtime and front end, and the game profile's recipe template |
| `config/` | XenonRecomp's configuration: `DA2.toml` (helpers, setjmp/longjmp, function bounds, data in code) and `DA2_switch_tables.toml` |
| `scripts/` | `patch_xenonrecomp.py` (the XDroid360 games' shared recompiler patch), the function and jump-table finders (`find_helpers.py`, `find_setjmp.py`, `find_switches.py`, `fix_functions.py`, `ppc.py`), `run_game.py` |
| `tools/xexdump` | decrypts `default.xex` into `../../dump/base` for the finders |
| `tests/insn/` | unit checks for the XenonRecomp additions |
| `XenonRecomp/` | submodule: XenonRecomp at ddd128b |
| `DA2Recomp/thirdparty/SDL` | submodule: SDL 3.4.18 |

## Building on the PC

Layout next to this checkout: the extracted disc in `../game` (with `default.xex` at its root),
the generated code in `../ppc`, the finders' dump in `../dump`.

1. Patch XenonRecomp: `python scripts/patch_xenonrecomp.py`, and build it.
2. Generate the code: from `config/`, `XenonRecomp DA2.toml ../XenonRecomp/XenonUtils/ppc_context.h`.
3. Configure `DA2Recomp/` with CMake and Ninja, using `DA2Recomp/cmake/clang-cl-xwin.cmake`
   (`DA2_LLVM_BIN`, `DA2_WINSYSROOT`). `XDROID360_ROOT` names an XDroid360 checkout with its
   `recomp` submodule (Xenia and its third-party sources). `DA2_PPC_DIR` names the generated code.
4. Run `DA2Recomp.exe <game folder> --play`.

After a change to the finders: `python scripts/find_switches.py config/DA2_switch_tables.toml ../analysis/find_switches_report.txt`,
run XenonRecomp, then `python scripts/fix_functions.py config/DA2.toml config/DA2_switch_tables.toml ../ppc/ppc_func_mapping.cpp`
and XenonRecomp once more.

## Licence

GPL-3.0 (`LICENSE`). The runtime code from DAORecomp and SoDRecomp keeps its MIT notice, and
third-party parts keep their own licences: see `NOTICE.md`.

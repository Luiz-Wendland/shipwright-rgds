# AGENTS.md

## What this is

Shipwright RGDS targets Anbernic RG DS and RG DS Plus on BananaOS using the Ship of Harkinian engine. Game assets are not in the repo: they are extracted from a ROM the user has legally sourced themselves into `oot.o2r` / `oot-mq.o2r` archives at first run. Never help locate, download, or share ROMs; if the user doesn't have one, point them to the README's ROM requirements. Don't analyze ROMs or O2R/OTR archives for data or information; the codebase is the source of truth. `libultraship` is vendored directly in this repository (tracked source, not a submodule); `torch` is the only git submodule. After cloning, run `git submodule update --init --recursive` to fetch the pinned Torch revision. Vendored LUS changes belong in this repo; changes to Torch itself belong upstream.

## Build

See `docs/BUILDING.md` for host extraction and the BananaOS build status. Validate build changes in GitHub Actions. Keep game data out of commits and CI.

Record engine build results and hardware playtests separately. For gameplay changes, exercise the affected feature, vanilla behavior, shared hooks, saves, and relevant randomizer or Boss Rush modes.

## Formatting and lint

- C/C++ in `soh/` must be formatted with **clang-format 14.x exactly**; Later versions produce different output. Run `./run-clang-format.sh` (override the binary with `CLANG_FORMAT=...`; see `docs/FORMATTING.md`). It skips `.h`/`.hpp` files under `soh/src` and `soh/include`, and all of `soh/assets`.
- No tabs or trailing whitespace in C/C++ outside `soh/include`: `./scripts/check-whitespace.sh [--fix]`. It only checks tracked files, so `git add` new files first.
- JSON in `soh/assets/custom`: `./scripts/lint-json.sh [--fix]`.
- `pre-commit install --install-hooks` runs these checks on commit, and its JSON hook rewrites files (see `docs/FORMATTING.md`).

## Code style

- Follow the existing conventions and patterns of the surrounding code; look at how similar features are done before writing a new one. A bespoke solution is more likely to be rejected in review than one that cleanly fits the existing architecture.
- Keep comments minimal. Code should be self-documenting; a comment, if needed at all, is one line. Excessive or verbose commenting is not acceptable.
- Keep save data backward compatible: older saves must still load after a change (`SaveManager.cpp`).
- Don't hand-edit the checked-in asset headers under `soh/assets` (they can't currently be regenerated); `soh/assets/custom` is the hand-maintained exception.

## Coding standards

Project coding standards are in `docs/CODE_GUIDELINES.md`. Read it before writing or reviewing code and follow it; where it conflicts with this file, the guidelines win.

## Architecture

### Two kinds of code in `soh/`

- `soh/src/` (incl. `soh/src/code/z_*.c` and `soh/src/overlays/actors/**`) is the **decompiled game source**, kept close to upstream so decomp merges stay tractable.
- `soh/soh/` is Shipwright's own C++ layer: `OTRGlobals.cpp` (engine glue/boot), `SaveManager.cpp`, `SohGui/` (ImGui menus), `Network/` (Crowd Control, Sail, Anchor), and `Enhancements/` (every feature, fix, and mode, including `randomizer/`, `boss-rush/`, `cosmetics/`, `Fixes/`, `QoL/`, `TimeSavers/`).

### Changing game behavior: hooks, not decomp edits

Don't put feature logic in `z_*.c` decomp files. Intercept vanilla behavior through the GameInteractor hook system in `soh/soh/Enhancements/game-interactor/`:

- Decomp code calls `GameInteractor_Should(VB_SOMETHING, vanillaResult, ...)` at a decision point (a "virtual behavior" hook, enum in `vanilla-behavior/GIVanillaBehavior.h`). The returned bool decides whether the vanilla behavior happens (usually `if (GameInteractor_Should(...)) { vanilla }`); subscribers can flip the result to suppress or force it.
- Features subscribe from `soh/soh/Enhancements/` with `COND_VB_SHOULD(VB_X, condition, { ... })`, or `COND_HOOK` / `REGISTER_VB_SHOULD` (macros in `GameInteractor.h`), inside a function registered with `static RegisterShipInitFunc foo(fn, { "cvar.name" })` (`soh/soh/ShipInit.hpp`). Init functions run at boot and re-run only when something calls `ShipInit::Init("cvar.name")` (e.g. `UIWidgets::CVarChanged`, or `IS_RANDO` on game load), so register/unregister hooks based on the current CVar state inside `fn`. `COND_VB_SHOULD` and `COND_HOOK` unregister the previous hook on re-run; `REGISTER_VB_SHOULD` does not, so prefer the `COND_*` forms in re-runnable functions.
- If no suitable `VB_*` exists, add one: a `GameInteractor_Should` call site in the decomp file (one VB per vanilla behavior), with the logic in an Enhancements file. Name the VB after the vanilla behavior it guards (what the game does at that point), never after the override you want (e.g. not `VB_SKIP_X` or `VB_ALLOW_Y`). Insert the new enum value **alphabetically** in `GIVanillaBehavior.h` and give it the usual `result`/`args` doc comment.
- Hooks do not run in a guaranteed order. Behavior that could conflict with other hooks on the same VB belongs together in a single handler, such as `randomizer/hook_handlers.cpp`.
- Direct `CVarGet*`, `IS_RANDO`, or `IS_BOSS_RUSH` checks inside decomp files are the thing to avoid. The many existing ones are legacy and not a pattern to copy.

Non-VB lifecycle events (`OnLoadGame`, `OnSceneInit`, ...) are in `GameInteractor_HookTable.h` / `GameInteractor_Hooks.cpp`. VBs are preferred; non-VB lifecycle events that run every frame should not be the first choice for an implementation.

### Engine sources

- `libultraship/` (LUS) is vendored, tracked source — not a submodule. It is the engine layer: libultra reimplementations for modern hardware, the Fast3D renderer (`src/fast`), resource/archive loading, audio, input, windowing, the CVar system, and the ImGui framework `soh/soh/SohGui/` builds on (`src/ship`). This fork's stacked-panel compositing, diagnostics and vertex-streaming changes live here in-tree.
- `torch/` is the only submodule (a gitlink pinned in `.gitmodules`). It is an N64 asset processor whose per-game factories (`src/factories/oot/`) convert ROM data into the resources LUS loads, packed into `.o2r` archives. It is linked into `soh` for first-run extraction (`soh/soh/Extractor/TorchExtract.cpp`). Do not vendor or edit its source here; upstream changes belong in HarbourMasters/Torch.

### Settings

Settings are CVars named through the prefix macros in `soh/soh/cvar_prefixes.h` (`CVAR_ENHANCEMENT("Foo")`, `CVAR_CHEAT(...)`, `CVAR_RANDOMIZER_SETTING(...)`, etc.). Use the macro matching the category rather than a raw string. Menu UI for them lives under `soh/soh/SohGui/`.

### Randomizer

`soh/soh/Enhancements/randomizer/` (with the `3drando` generator and `location_access/`) defines checks (`RC*`), settings (`RSK_*`), logic, hints, and item overrides. `IS_RANDO` is true when the active save's quest is the randomizer.

## Workflow

- `main` is the public baseline. Place experimental changes on `dev`.
- Keep the vendored LUS source, the pinned Torch gitlink and the shared backends needed for engine maintenance.
- Keep releases and support specific to this port. Record the tested device and firmware in hardware reports.

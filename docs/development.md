# Development

## Branches

- `main` is the public baseline: Shipwright plus the portable RG DS port and its CI.
- `dev` carries experimental work (for example changes under `soh/soh/Enhancements/`,
  extra instrumentation in `libultraship/`, or `bananaos/` tuning). Promote to
  `main` only after validation.
- Use isolated worktrees for parallel changes. Do not start experimental work from
  a dirty local checkout of the port source.

## Source layout

- `libultraship/` is vendored, tracked source, including the port's Fast3D,
  stacked-panel, telemetry and vertex-streaming changes. Edit it in this repo.
- `torch/` is the only git submodule (gitlink pinned to the revision in `.gitmodules`).
  Run `git submodule update --init --recursive` after cloning. Torch source changes
  belong upstream.
- `soh/src/` is decompiled game source kept close to upstream; new behavior belongs
  in the Shipwright layer under `soh/soh/` via the GameInteractor hooks. See
  [AGENTS.md](../AGENTS.md) and [CODE_GUIDELINES.md](CODE_GUIDELINES.md).

## Builds and checks

- Host extraction: follow [BUILDING.md](BUILDING.md). Game archives come from the
  developer's own legally sourced dump and stay outside the repository.
- ARM64 target: `.github/workflows/build-arm64.yml` builds `soh.elf` with
  `-DUSE_OPENGLES=1` and publishes only the ELF, its checksum and `file` output.
  See [NOTICE-THIRD-PARTY.md](../NOTICE-THIRD-PARTY.md) for what is not distributed.
- Run `./scripts/check-whitespace.sh`, `./scripts/lint-json.sh` and
  `./run-clang-format.sh` (clang-format 14.x) before a C/C++ change; `pre-commit`
  wires these into commits. `git diff --check` must be clean.
- `validation.yml` runs on pushes and pull requests to `main` and `dev`.
  `build-arm64.yml` runs on pushes and PRs to `main` and on manual dispatch; its
  concurrency group cancels an in-progress run on the same ref, so avoid pushing
  to `main` while a run is active. Send review changes to `dev` first.

## Runtime diagnostics

`SoH.sh` sets `SDL_BANANA_PANELS=stack` for the stacked panels. Optional gates:
`SOH_BANANA_VBO_MODE` (`baseline`, `map`, `ring`, `ring-unsync`, `persistent`),
`SOH_BANANA_DIAG=1` and `SOH_BANANA_PROFILE=2`. Logs go to `soh/soh.log` beside
the executable. These are diagnostic switches, not release defaults.

## Hardware reports

Record the device model, BananaOS version, build commit and what was actually
observed; keep such reports separate from CI results. Never commit ROM dumps,
O2R/OTR archives, saves, firmware libraries or captured game assets.

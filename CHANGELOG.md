# Changelog

All notable changes to Shipwright RGDS are recorded here. The fork has no published
release yet, so entries are grouped under `Unreleased` with the date they landed on
the public branches. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased] — 2026-11-29

### Added

- Public baseline derived from [HarbourMasters/Shipwright](https://github.com/HarbourMasters/Shipwright), with the RG DS / RG DS Plus BananaOS port on top.
- `.github/workflows/build-arm64.yml`: AArch64 `soh.elf` artifact with `SHA256SUMS` and `elf-info.txt`, built on a public runner without game data or firmware files.
- `bananaos/`: AArch64 build scripts, toolchain file, controller database, launcher defaults and the `SoH.sh` launcher entry.
- Dual-screen HUD pass and stacked-panel compositing for the lower display (see [docs/hud.md](docs/hud.md)).
- Documentation for [installation](docs/installation.md), [controls](docs/controls.md), [building](docs/BUILDING.md), [credits](docs/CREDITS.md), the [HUD](docs/hud.md), [development](docs/development.md) and the [icon](docs/icon.md); plus `branding/icon.png`.
- Third-party attribution in `NOTICE-THIRD-PARTY.md` and `THIRD_PARTY_NOTICES.md`, and the Shipwright asset license in `ASSETS-LICENSE.md`.

### Changed

- `libultraship` is vendored in-tree with the port's Fast3D, stacked-panel, telemetry and vertex-streaming changes; `torch` is the only git submodule and stays pinned.
- CI installs SDL2_net through its CMake config for the ARM64 build and tolerates older git when applying vendored dependency patches.

### Notes

- No ROM dump, `.o2r` / `.otr` archive, save file, firmware library, toolchain binary or credential is distributed here. Players extract game archives from their own legally sourced dump.
- Device support is experimental. CI verifies that the executable is a 64-bit AArch64 ELF; it does not claim on-device performance or frame-rate results.

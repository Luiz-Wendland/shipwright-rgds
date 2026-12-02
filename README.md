<h1 align="center">Shipwright RGDS</h1>

<p align="center">
  Experimental native ARM64 port of Ship of Harkinian for Anbernic RG DS and RG DS Plus.
</p>

<p align="center">
  <a href="docs/installation.md">Installation</a> ·
  <a href="docs/controls.md">Controls</a> ·
  <a href="docs/BUILDING.md">Building</a>
</p>

## Development Status

Shipwright RGDS targets BananaOS and a dedicated lower-screen interface for Ocarina of Time.
The `dev` branch carries the BananaOS RG DS port source on top of the upstream engine baseline:
`libultraship` is vendored (`da6daf1`) with the port's Fast3D, stacked-panel, telemetry,
vertex-streaming and F3DVtx diagnostics changes. Device support is experimental. The opt-in Fast3D gameplay trace (`SOH_BANANA_GAMEPLAY_TRACE=1`) records bounded diagnostic metrics, not replayable game assets. The goal is 320x240 at 60 FPS with normal game speed; this is not a verified result.

<!-- Add paired RG DS hardware captures after a build can be cited. -->

## ARM64 ELF build

On `dev`, `.github/workflows/build-arm64.yml` cross-compiles `soh.elf` on an x86-64 Ubuntu runner using pinned Bootlin AArch64 2025.08-1 and release-derived BananaOS dependencies. It verifies the ELF architecture and exact dynamic dependencies. The workflow targets pushes and pull requests against `main` and supports manual dispatch. ROMs, game archives and saves are not build inputs or published artifacts. The older `main` baseline uses a native AArch64 runner; see the workflow on the branch being built.

The artifact `soh-bananaos-rgds-aarch64` contains:

* `soh.elf` — AArch64 (little-endian, 64-bit) executable;
* `SHA256SUMS` — checksum of that ELF;
* `elf-info.txt` — `file` output used by the CI verification step.

The workflow builds only the `soh` target; no ROM or OTR/O2R extraction is involved. At runtime
the port expects the BananaOS system libraries (SDL2, EGL, GLESv2) and a legally extracted
OTR/O2R set placed next to the executable. Optional runtime gates:
`SOH_BANANA_PANELS=stack`, `SOH_BANANA_VBO_MODE` (`baseline`, `map`, `ring`, `ring-unsync`,
`persistent`), `SOH_BANANA_DIAG=1`, `SOH_BANANA_PROFILE=2`.

## Compatibility

| Target | Status |
| --- | --- |
| RG DS Plus with BananaOS | Experimental target |
| RG DS with BananaOS | Experimental target, hardware verification pending |

## Installation

A public BananaOS package is pending. A compatible, legally obtained game dump is required to generate the game's asset archive. See [Installation](docs/installation.md) for the asset and update paths.

## Credits

- [Harbour Masters / Shipwright](https://github.com/HarbourMasters/Shipwright) maintains Ship of Harkinian.
- [zeldaret/oot](https://github.com/zeldaret/oot) provides the Ocarina of Time decompilation.
- [libultraship](https://github.com/kenix3/libultraship) provides the engine and Fast3D renderer.
- [Torch](https://github.com/HarbourMasters/Torch) provides the ROM extraction tools.
- [BananaLinux](https://github.com/JorreFog/BananaLinux) provides the target firmware and SDL panel support.

See the [project credits](docs/CREDITS.md), [original artwork credits](CREDITS.md), [asset license](ASSETS-LICENSE.md), [baseline notices](NOTICE-THIRD-PARTY.md) and [vendored-source notices](THIRD_PARTY_NOTICES.md).

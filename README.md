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
This branch carries the BananaOS RG DS port source on top of the upstream engine baseline:
`libultraship` is vendored (`da6daf1`) with the port's Fast3D, stacked-panel, telemetry,
vertex-streaming and F3DVtx diagnostics changes. Device support is experimental.

<!-- Add paired RG DS hardware captures after a build can be cited. -->

## ARM64 ELF build

`.github/workflows/build-arm64.yml` builds `soh.elf` on a public GitHub-hosted AArch64 runner
from public package sources. It runs on pushes and pull requests against `main` and can also
be started manually (`workflow_dispatch`). No ROM, OTR/O2R archive, save file, firmware image,
firmware-provided EGL/GLES/SDL library, toolchain binary or credential is required or published.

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

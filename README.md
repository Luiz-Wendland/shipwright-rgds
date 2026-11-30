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

The [build-arm64 workflow](.github/workflows/build-arm64.yml) runs on an x86_64 GitHub-hosted
runner and cross-compiles `soh.elf` with the SHA-256-pinned Bootlin 2025.08-1 AArch64 toolchain.
It uses static third-party dependencies and links against BananaOS's patched SDL2 and GLESv2.
The workflow runs for pushes and pull requests against `main` and supports manual runs on
a selected branch or tag.

The `soh-bananaos-rgds-aarch64` artifact contains `soh.elf`, `SHA256SUMS`,
`needed.txt` and `elf-info.txt`. The ELF uses `/lib/ld-linux-aarch64.so.1` and exactly seven
BananaOS dynamic dependencies. The workflow builds the executable from public sources.
Supply your own extracted game data when installing.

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

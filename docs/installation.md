# Installation

A BananaOS package for Shipwright RGDS is pending. The host build in [Building](BUILDING.md) is for extraction and development.

Verify the SHA-1 of your own Ocarina of Time dump against the [supported versions](supportedHashes.json). Use the host `ExtractAssets` target to generate `oot.o2r` or `oot-mq.o2r` and `soh.o2r`. Keep these archives in your own installation.

The prototype launcher uses a `SoH.sh` entry and an adjoining `soh/` directory in BananaOS Ports. The launcher sets `SHIP_HOME` to `soh/`. The game reads its O2R archives and settings there and writes `soh.log` there. An eventual public package will document the firmware and runtime dependencies for its build.

When updating an existing developer installation, keep a backup of the game directory. Preserve the asset archives, saves, mods and `shipofharkinian.json`.

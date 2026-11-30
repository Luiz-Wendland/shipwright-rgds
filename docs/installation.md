# Installation

Download the `soh-bananaos-rgds-aarch64` artifact from the
[build-arm64 workflow](../.github/workflows/build-arm64.yml) and confirm its commit and
`SHA256SUMS`. Use the launcher and default settings from the same source revision.

Verify the SHA-1 of your own Ocarina of Time dump against the [supported versions](supportedHashes.json).
Use the host `ExtractAssets` target for `oot.o2r` or `oot-mq.o2r` and `GenerateSohOtr` for
`soh.o2r`. See [Building](BUILDING.md) for the host tools.

In BananaOS Ports, place `bananaos/SoH.sh` at the top level. Place `soh.elf`, your
O2R archives and `bananaos/shipofharkinian.default.json` in the adjoining `soh/`
directory. Copy `bananaos/rgds-gamecontroller.db` into the same directory as
`gamecontrollerdb.txt`. The launcher seeds settings on first launch and writes `soh.log` in that
directory. Start **SoH** through the Ports menu so BananaOS hands off both displays.
Use the firmware's SDL2 and GLESv2.

For an update, back up the current launcher and game directory. Retain your O2R
archives, `Save/`, mods and `shipofharkinian.json`. See the
[optional C-stick profile](../bananaos/CONTROLS.md) for its launcher setting and configuration.

# Building

GitHub Actions builds the BananaOS AArch64 executable. The host tools generate the separate asset archives from your game dump.

## Host tools on Linux

- Use CMake, Ninja, Git and a C/C++ toolchain. The repository records its [minimum compiler versions](../linux-build-deps).
- Follow the [Shipwright build guide at the baseline revision](https://github.com/HarbourMasters/Shipwright/blob/5b388a253f3e234e380d18f5db2a2b366b63f26e/docs/BUILDING.md) for host dependencies and troubleshooting.
- `libultraship` is vendored in-tree (tracked source, not a submodule), including this port's Fast3D and stacked-panel changes. Only `torch` is a git submodule; fetch its pinned revision with `git submodule update --init --recursive`. Keep that pin when diagnosing the baseline.

From the repository root:

```bash
cmake -S . -B build-host -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSOH_TOOLS_ONLY=ON -DSOH_ROM_PATH=/absolute/path/to/your/dump.z64
cmake --build build-host --target ExtractAssets
```

See the [supported ROM hashes](supportedHashes.json). The tools write game archives to `build-host/soh/`. `ExtractAssets` creates the ROM-derived archive with Torch. `GenerateSohOtr` packages the engine's separate custom resources and shaders into `soh.o2r`. For a host engine build, use the full upstream dependencies and omit `SOH_TOOLS_ONLY`.

## ARM64 target

Run the [build-arm64 workflow](../.github/workflows/build-arm64.yml) on the branch you
want to build. Download the `soh-bananaos-rgds-aarch64` artifact for the matching commit and
verify it with `sha256sum -c SHA256SUMS` from the extracted artifact directory.

The workflow uses Bootlin 2025.08-1 on an x86_64 runner, targets AArch64 with OpenGL ES,
and links against the patched SDL2 and GLESv2 from BananaOS. See [Installation](installation.md)
for the launcher and asset layout.

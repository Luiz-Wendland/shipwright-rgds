# Building

The repository contains the Shipwright engine and experimental BananaOS port. Build host tools to generate archives from your own game dump. ARM64 CI produces an ELF artifact; a public installable package remains pending.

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

The `dev` workflow cross-compiles with pinned Bootlin AArch64 2025.08-1 on x86-64 Ubuntu, using release-derived BananaOS dependencies and checking the exact ELF dependency list. See [the workflow](../.github/workflows/build-arm64.yml). The port targets Cortex-A55, OpenGL ES and the patched SDL2 runtime from BananaOS. Its launcher relies on the firmware's stacked panel support. The target executable and its locally generated archives are separate inputs to the package. Keep firmware and local game archives outside the repository.

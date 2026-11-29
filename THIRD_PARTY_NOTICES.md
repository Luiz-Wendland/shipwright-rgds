# Third-party notices

This fork is derived from [HarbourMasters/Shipwright](https://github.com/HarbourMasters/Shipwright).
Upstream source notices, contributor credits and asset licensing remain in
`CREDITS.md`, `ASSETS-LICENSE.md`, `docs/CREDITS.md` and the upstream source
headers. Original game assets are extracted by the player from a legally
acquired ROM; they are not part of this repository.

## Source redistributed in this repository

### libultraship (vendored under `libultraship/`)

Upstream: https://github.com/Kenix3/libultraship — imported at commit
`da6daf1a50a5e46d6641408d52227e31e85e46df` (`port-maintenance`), with local
BananaOS modifications (stacked-panel compositing, Fast3D diagnostics, vertex
streaming / F3DVtx instrumentation).

License: MIT, Copyright (c) 2022 kenix3 kenixwhisperwind@gmail.com.
The full license text is included at `libultraship/LICENSE`.

### Torch (git submodule, not vendored here)

Upstream: https://github.com/HarbourMasters/Torch — referenced as a submodule
pinned to `2ab12fe9660aec04e02ee89fe81baed304a1a1d6`; only the gitlink is in
this repository. License: MIT, Copyright (c) 2023 Lywx admin@undervolt.dev.

## Dependencies retrieved at build time (not redistributed here)

CMake FetchContent / system packages fetch the following from their own public
upstreams during a build; their licenses and notices come with those
distributions: ImGui, StormLib, stb, libgfxd, ThreadPool, prism-processor,
Monocypher, TinyCC, SDL2, SDL2_net, zlib, bzip2, libzip, libogg, libvorbis,
opus, opusfile, tinyxml2, nlohmann/json, libpng, spdlog, GLEW, Mesa EGL/GLES.

No binary copy of any of these libraries is committed to this repository.

## Not included

No ROM dump, `.otr`/`.o2r` archive, save file, firmware image, firmware library
(EGL/GLESv2/gallium), sysroot dependency bundle, cross-toolchain binary or
credential is distributed here. The AArch64 CI artifact contains only the
compiled `soh.elf` (plus its checksum and `file` output) and expects the target
device to supply its own system libraries and legally extracted game archives
at runtime.

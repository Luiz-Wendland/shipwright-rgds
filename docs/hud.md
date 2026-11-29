# Dual-screen HUD

RG DS and RG DS Plus have two stacked LCD panels. The port renders the 3D view to
the upper panel and redirects the HUD to a separate, fixed-size framebuffer so it
is presented on the lower panel without stretching with the window.

## Runtime path

`bananaos/SoH.sh` prepares the display before starting `soh.elf`:

- `SDL_VIDEODRIVER=offscreen` and `SDL_BANANA_PANELS=stack` select BananaOS's
  patched SDL2 stacked-panel presentation (1024x1536 on RG DS Plus, 640x960 on
  RG DS). The bundled `lib` directory must not contain a replacement SDL2; the
  firmware library from `/usr/lib` is required.
- The launcher re-enables the lower-panel backlight using `/run/banana/panel-off`
  and restores settings from `shipofharkinian.default.json` when the settings
  file is missing or empty.

## Engine path

`soh/soh/Enhancements/DualScreenHUD/` owns the HUD pass:

- `InitFramebuffer` creates a 320x240 (4:3) secondary framebuffer through the
  Fast3D interpreter with `resize=false` and `forceFixedAspect=true`, so the HUD
  never adopts the stacked window's aspect ratio.
- `BeginHudPass` selects that framebuffer, temporarily sets a 4:3 aspect ratio and
  clears it; `PauseHudPass` / `ResumeHudPass` bracket work that must return to the
  main target; `EndHudPass` restores the previous framebuffer and aspect ratio.
- `PresentFrame` is intentionally empty: libultraship composes the stacked
  viewports before `SDL_GL_SwapWindow()`.

The HUD pass is active only when `SDL_BANANA_PANELS=stack` is set and the
`Enhancement.DualScreenHUD` CVar (`CVAR_ENHANCEMENT("DualScreenHUD")`) is non-zero;
that CVar defaults to 1. Host builds therefore keep the vanilla single-screen HUD.

## Status

This is an experimental target. The public CI checks that the ARM64 ELF builds;
it does not validate panel output, touch input or performance on a device. See
[development.md](development.md) for how hardware reports are recorded.

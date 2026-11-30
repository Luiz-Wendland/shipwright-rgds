# RG DS / RG DS Plus controls

The shipped profile is unchanged: the right stick is deliberately absent from
`rgds-gamecontroller.db`, and `shipofharkinian.default.json` keeps the original N64
bindings. This document describes that baseline and the optional C-stick
profile, which is inert unless a launcher explicitly opts in.

## Physical map (baseline)

SDL mapping GUID: `190000004b4800000111000000010000` (`RetroGame Joypad`,
platform Linux). The game loads the packaged `gamecontrollerdb.txt`; a probe on
the device reported the full GUID `19009b4d4b4800000111000000010000`, which SDL
normalizes to the CRC-stripped form used here.

| Physical input | SDL name | N64 action |
| --- | --- | --- |
| Left stick | `leftx:a0`, `lefty:a1` | Analog movement |
| A / B | `a:b1` / `b:b0` | A / B |
| X / Y | `x:b2` / `y:b3` | C-up / C-down |
| L / R shoulder | `leftshoulder:b4` / `rightshoulder:b5` | Z / R |
| L2 / R2 | `lefttrigger:b6` / `righttrigger:b7` | C-left / C-right |
| L3 / R3 | `leftstick:b11` / `rightstick:b12` | L / (unbound) |
| D-pad | `dpup:b13` .. `dpright:b16` | D-pad |
| Start | `start:b9` | Start (pause, inventory) |
| Select | `back:b8` | Shipwright menu toggle (lower panel) |
| F | `guide:b10` | Held with Start: exit to launcher |
| Lower touchscreen | evdev touch | Shipwright menu, lower panel only |

Select and F are consumed by the port/menu layer and are never assigned to N64
actions in either controller JSON. Exit is a chord (`GUIDE + START`) handled in
`libultraship/src/fast/Fast3dGui.cpp`; pressing Start alone still pauses the
game, and pressing Select alone still toggles the menu. Do not bind SDL buttons
4 (`back`) or 5 (`guide`) in `ButtonMappings`: the static check rejects it.

## Optional C-stick profile

`SOH_RGDS_ANALOG=1 ./SoH.sh` enables the profile without changing the default
files or any renderer/benchmark setting:

- `gamecontrollerdb-analog.txt` adds `rightx:a2,righty:a3` to the same GUID.
  SDL loads `SDL_GAMECONTROLLERCONFIG` with USER priority, so this mapping wins
  over the packaged `gamecontrollerdb.txt` loaded later by `Context.cpp`.
- `shipofharkinian.analog.default.json` is used only when the active
  `shipofharkinian.json` is missing or empty. It keeps every existing binding
  and adds four axis-direction bindings to the C buttons: right-stick X
  negative/positive to C-left/C-right, right-stick Y negative/positive to
  C-up/C-down. X/Y/L2/R2 still work. An existing settings file is never
  overwritten; bind the C buttons in the in-game input editor, or replace the
  settings file deliberately.
- When the variable is absent or not `1`, behavior is byte-for-byte the current
  profile. Benchmarks and the stacked-panel compositor are not touched.

The right-stick axis indices are a hypothesis from the kernel driver
(`ABS_RX`/`ABS_RY`) and SDL's usual Linux axis order; they are not confirmed on
hardware. The firmware masks those axes in its own menu because they jitter at
rest (~110 events/s). The game's `SDLAxisDirectionToButtonMapping` applies a
25% stick threshold, but idle-axis noise and CPU cost still need a device check
before this profile is recommended. `a2`/`a3` must be verified with an evdev/SDL
probe; if the device reports different indices, change only the analog db.

## Static verification

```bash
bash bananaos/check-controls.sh
git diff --check
bash -n bananaos/SoH.sh bananaos/build-arm64.sh
```

The checker validates SDL mapping syntax, GUID parity, that the default db has
no right-stick axes, that the analog JSON differs from the default JSON only in
the four C-stick bindings, and that Select/F/Start keep their system roles. It
needs no ROM, save, build, network or device. Device validation (still pending)
is: right-stick direction and idle behavior, C-button presses in gameplay,
Select menu toggle, Start pause, F+Start exit, and touch on the lower panel.

#!/usr/bin/env bash

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GAME_DIR="$SCRIPT_DIR/soh"

cd "$GAME_DIR" || exit 1
export SHIP_HOME="$GAME_DIR"

chmod +x ./soh.elf 2>/dev/null

# BananaOS turns off the lower backlight for ports; turn it back on.
PANEL_OFF=/run/banana/panel-off
if [ -r "$PANEL_OFF" ] && IFS= read -r backlight < "$PANEL_OFF"; then
    case "$backlight" in
        /sys/class/backlight/*)
            printf '0\n' > "$backlight/bl_power" 2>/dev/null
            rm -f "$PANEL_OFF"
            ;;
    esac
fi

# Optional C-stick profile: the right stick is opt-in because its ABS_RX/RY
# axes jitter at rest on the RG DS Plus. The default profile stays untouched.
ANALOG_PROFILE=0
if [ "${SOH_RGDS_ANALOG:-0}" = "1" ]; then
    ANALOG_PROFILE=1
fi

# Recover missing or empty settings using a same-directory rename.
# Any existing backup remains available for recovering custom settings.
if [ ! -s shipofharkinian.json ]; then
    default_config=./shipofharkinian.default.json
    if [ "$ANALOG_PROFILE" = 1 ] && [ -s ./shipofharkinian.analog.default.json ]; then
        default_config=./shipofharkinian.analog.default.json
    fi
    tmp="$(mktemp ./shipofharkinian.json.XXXXXX)" || exit 1
    if ! cp "$default_config" "$tmp" || ! mv -f "$tmp" ./shipofharkinian.json; then
        rm -f "$tmp"
        exit 1
    fi
fi

# SDL loads this hint with USER priority, so it wins over gamecontrollerdb.txt.
if [ "$ANALOG_PROFILE" = 1 ] && [ -s ./gamecontrollerdb-analog.txt ]; then
    analog_mapping="$(head -n 1 ./gamecontrollerdb-analog.txt)"
    if [ -n "$analog_mapping" ]; then
        export SDL_GAMECONTROLLERCONFIG="$analog_mapping"
    fi
fi

# The offscreen video driver can present without SDL keyboard focus.
export SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1

# Method B: zero-copy GBM stacked panels (1024x1536 on RG DS Plus, 640x960 on RG DS)
# Do NOT bundle libSDL2-2.0.so.0 in ./lib so BananaOS's patched SDL2 in /usr/lib is used.
export SDL_VIDEODRIVER=offscreen
export SDL_BANANA_PANELS=stack
export SDL_BANANA_TRACE=1
export LD_LIBRARY_PATH="$GAME_DIR/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

exec ./soh.elf > "$GAME_DIR/soh.log" 2>&1

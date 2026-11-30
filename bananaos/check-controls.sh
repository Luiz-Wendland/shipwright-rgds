#!/usr/bin/env bash
# Static checks for the RG DS controller profiles. No build, ROM or device needed.
set -euo pipefail

script_dir="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$script_dir/.." && pwd)"

bash -n "$script_dir/SoH.sh"
bash -n "$script_dir/build-arm64.sh"

python3 - "$script_dir" <<'PY'
import copy
import json
import re
import sys
from pathlib import Path

banana = Path(sys.argv[1])


def mapping_line(name):
    lines = [line.strip() for line in (banana / name).read_text().splitlines()]
    lines = [line for line in lines if line and not line.startswith("#")]
    assert len(lines) == 1, f"{name}: expected one mapping, got {len(lines)}"
    fields = lines[0].rstrip(",").split(",")
    assert len(fields) >= 3, f"{name}: too few fields"
    guid, title = fields[0], fields[1]
    assert re.fullmatch(r"[0-9A-Fa-f]{32}", guid), f"{name}: bad GUID {guid}"
    attrs = {}
    for field in fields[2:]:
        assert ":" in field, f"{name}: bad field {field!r}"
        key, value = field.split(":", 1)
        assert key not in attrs, f"{name}: duplicate field {key}"
        assert re.fullmatch(r"[a-z0-9]+", key), f"{name}: bad field name {key}"
        assert re.fullmatch(r"[abdh]\d+(\.\d+)?|[A-Za-z]+", value), f"{name}: bad value {value}"
        attrs[key] = value
    return guid, title, attrs


required = {
    "a", "b", "back", "dpdown", "dpleft", "dpright", "dpup", "guide",
    "leftshoulder", "leftstick", "lefttrigger", "leftx", "lefty",
    "rightshoulder", "rightstick", "righttrigger", "start", "x", "y", "platform",
}

default_guid, default_name, default_attrs = mapping_line("rgds-gamecontroller.db")
analog_guid, analog_name, analog_attrs = mapping_line("rgds-gamecontroller-analog.db")
assert default_guid.upper() == analog_guid.upper() == "190000004B4800000111000000010000", default_guid
assert default_name == analog_name == "RetroGame Joypad", default_name
assert required <= default_attrs.keys(), sorted(required - default_attrs.keys())
assert "rightx" not in default_attrs and "righty" not in default_attrs
assert analog_attrs.get("rightx") == "a2" and analog_attrs.get("righty") == "a3"
assert {k: v for k, v in analog_attrs.items() if k not in ("rightx", "righty")} == default_attrs

default_json = json.loads((banana / "shipofharkinian.default.json").read_text())
analog_json = json.loads((banana / "shipofharkinian.analog.default.json").read_text())

expected = copy.deepcopy(default_json)
controllers = expected["CVars"]["gSettings"]["Controllers"]
mappings = controllers["ButtonMappings"]
buttons = controllers["Port1"]["Buttons"]
stick_c = ((1, 2, 1), (2, 2, -1), (4, 3, 1), (8, 3, -1))
for bit, axis, direction in stick_c:
    key = "P0-B{}-SDLA{}-AD{}".format(bit, axis, "P" if direction == 1 else "N")
    assert key not in mappings, key
    mappings[key] = {
        "AxisDirection": direction,
        "Bitmask": bit,
        "ButtonMappingClass": "SDLAxisDirectionToButtonMapping",
        "SDLControllerAxis": axis,
    }
    list_key = "{}ButtonMappingIds".format(bit)
    assert buttons[list_key].endswith(","), list_key
    buttons[list_key] += key + ","
assert analog_json == expected, "analog JSON differs from default JSON outside the C-stick bindings"

for label, config in (("default", default_json), ("analog", analog_json)):
    ctrl = config["CVars"]["gSettings"]["Controllers"]
    for key, value in ctrl["ButtonMappings"].items():
        if value.get("ButtonMappingClass") == "SDLButtonToButtonMapping":
            assert value["SDLControllerButton"] not in (4, 5), (label, key, "Select/F must stay system hotkeys")
    assert ctrl["Port1"]["Buttons"]["4096ButtonMappingIds"] == "P0-B4096-SDLB6,", label
    assert ctrl["ButtonMappings"]["P0-B4096-SDLB6"]["SDLControllerButton"] == 6, label

for name, needle in (
    ("build-arm64.sh", "gamecontrollerdb-analog.txt"),
    ("build-arm64.sh", "shipofharkinian.analog.default.json"),
    ("SoH.sh", "SOH_RGDS_ANALOG"),
    ("SoH.sh", "SDL_GAMECONTROLLERCONFIG"),
):
    assert needle in (banana / name).read_text(), (name, needle)

print("controls profiles OK")
PY

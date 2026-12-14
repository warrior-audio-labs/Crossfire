#!/usr/bin/env python3
"""Panel/count audit for the Crossfire channel-groups amendment."""
import itertools, json, pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
cpp = (ROOT / "src" / "Crossfire.cpp").read_text() + (ROOT / "src" / "CrossfireExpander.cpp").read_text()
svg = (ROOT / "res" / "Crossfire.svg").read_text()
fail = []
W, H = 2025, 380

widgets = []
# Groups column (appended creation in widget code).
for g in range(1, 5):
    y = 94 + (g - 1) * 80
    widgets.append((f"G{g}Level", 1895, y, 14))
    widgets.append((f"G{g}Mute", 1945, y, 11))
    widgets.append((f"G{g}Solo", 1980, y, 11))
# Existing extremes that could collide: FX slot 2 rightmost column (x=1800 knobs/jacks).
for i, y in enumerate([92, 120, 148, 176, 204, 232, 260, 288]):
    widgets.append((f"FX2r{i}", 1800, y, 14))
# Master band right end (existing).
widgets.append(("MasterProtApprox", 1814, 60, 14))

for lab, x, y, r in widgets:
    if x - r < 0 or x + r > W or y - r < 0 or y + r > H:
        fail.append(f"OOB {lab} ({x},{y}) r{r}")
for a, b in itertools.combinations(widgets, 2):
    if abs(a[1]-b[1]) < a[3]+b[3] and abs(a[2]-b[2]) < a[3]+b[3]:
        fail.append(f"OVERLAP {a[0]} / {b[0]}")

for tok in ["Crossfire::groupLevelParamId(g)", "Crossfire::groupMuteParamId(g)", "Crossfire::groupSoloParamId(g)"]:
    if tok not in cpp:
        fail.append(f"group widget helper call missing: {tok}")
if "Vec(1895.f, y)" not in cpp or "Vec(1945.f, y)" not in cpp or "Vec(1980.f, y)" not in cpp:
    fail.append("group widget coordinates not found in widget code")

for tok in ["groupAssign[16]", "channelGroups", "groupLevelGain", "anyGroupSoloActive", "groupGain[ec]", "GROUP1_LEVEL_PARAM = PARAMS_LEN_OLD"]:
    if tok not in cpp:
        fail.append(f"missing token {tok}")

for lab in ["Group 1", "Group 4", "Level", "Mute", "Solo"]:
    if lab not in svg:
        fail.append(f"SVG label missing {lab}")
if 'width="2025"' not in svg:
    fail.append("SVG width not widened to 2025")

man = json.loads((ROOT / "plugin.json").read_text())
print("plugin.json version:", man.get("version"))

if fail:
    print("AUDIT FAIL:")
    for f in fail: print(" -", f)
    sys.exit(1)
print(f"AUDIT CLEAN: {len(widgets)} checked widgets in {W}x{H}, group widgets/labels/tokens OK")

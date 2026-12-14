# Crossfire Channel Groups — Design Amendment

Amendment to `Module_Specs.md`, `Implementation_Plan.md`, and
`Accessibility_Notes.md`. Design only — **written 2026-12-14,
ready to enter the build queue, but NOT queued and NOT authorised
for build yet** (owner instruction: write the amendments so they
are ready to go in the build queue, but do not queue any builds
yet). Mirrors the proven FD16 channel-groups implementation
(`fd16/src/Fd16.cpp`, appended 2026-12-11) adapted to Crossfire's
16 channels (main 1–8 + Crossfire Expander 9–16).

## Behaviour (frozen)

- **4 groups**, each: Level (dB −90…+90, default 0 dB), Mute
  (Off/On, default Off), Solo (Off/On, default Off). Spoken names:
  "Group N Level", "Group N Mute", "Group N Solo".
- **Assignment:** one group per channel (or unassigned), set from
  the main module's context menu ("Channel groups" submenu, one
  check item per channel 1–16 per group; selecting a channel in a
  group removes it from any other group). The expander has no
  assignment UI. Default: all channels unassigned.
- **Persistence:** `channelGroups[16]` (ints 0–4) in the main
  module JSON (`dataToJson`, additive key) and in mixer-config
  files (save always writes it; load with the key absent →
  all unassigned). Cleared by module reset (`resetAllDefaults`)
  and by loading a mixer config without the key. Unassigned
  channels are unaffected by all group controls.
- **Semantics (post-fader tap, FD16-exact):** for each channel,
  `active = !channelMuted && !groupMuted && (!anySolo || channelSolo || groupSolo)`,
  where `anySolo` is true if any channel solo (main or expander)
  **or any group solo with a member** is active across both boxes;
  `targetGain = active ? level × groupGain : 0`, smoothed by the
  existing per-channel gain smoothing. Group gain from dB:
  `db <= −90 → 0`, else `10^(db/20)`. The smoothed gain already
  feeds the direct outputs and master sum, so groups affect
  stems/direct taps/master identically, as on FD16. Returns and
  master FX are unaffected.
- **Expander link:** `CrossfireMainToExpMsg` gains
  `groupGain[8]`, `groupMuted[8]`, `groupSolo[8]` (resolved
  per-expander-channel values, FD16 pattern) and its `anySolo`
  becomes `ownAnySolo || groupAnySolo` covering all 16 channels.
  Main and expander ship in the same plugin package, so the
  struct extension is safe within a release. The expander applies
  the identical post-fader formula with its received values; its
  panel and parameters are unchanged.

## Parameters (append-only patch compatibility)

Appended after the existing `PARAMS_LEN` (162 in the current
build — builder confirms at build time against the then-current
enum end): `GROUP1_LEVEL_PARAM … GROUP4_SOLO_PARAM` (4 × Level/
Mute/Solo = 12 new IDs, `PARAMS_LEN` 162 → 174 in current terms).
Old patches load with group defaults (0 dB, Off, Off) and all
channels unassigned — behaviour identical to today. Level knob
quantity speaks dB (`"%.0f dB"`), range −90…+90.

## Panel

Main panel widened 1845px → 2025px (380px height unchanged);
existing control positions unmoved. Groups column appended at the
right end (builder coordinates at build, 4 group blocks stacked:
Level knob + Mute + Solo switches each, labels above every
control, "Group 1"–"Group 4" headers). Group controls are created
after all existing widgets (tab order last, FD16 precedent);
assignment itself is context-menu only, as on FD16. SVG
regenerated at the new width; right-edge screws move with
`box.size`.

## Implementation steps (when authorised)

1. Append the 12 params + config (names/ranges above); extend
   `channelGainTarget()` logic in main and the expander's copy
   with the group formula; compute combined `anySolo` incl.
   group solos on both modules.
2. Extend `CrossfireMainToExpMsg`; main fills per-channel group
   values for expander channels each flip.
3. JSON: `channelGroups[16]` in `dataToJson`/`dataFromJson` and
   mixer-config save/load; clear in `resetAllDefaults()`.
4. Context menu assignment submenu on main only; panel widening
   + SVG regeneration; audit gate (bounds/overlaps/monotonic
   appended creation/labels/dead-control scan).
5. Verification: compile, panel audit, python replica spot-checks
   (group gain curve, solo-in-place truth table across
   channel/group solos, patch-compat load of a pre-group patch),
   Rack Scanner source mode, mandatory completion sweeps,
   plain-named test package, hash-verified install. GitHub
   publish + live-machine copy only on owner explicit go-ahead.

## Acceptance (by ear, VoiceOver + RackAccess)

- Assign channels from the main menu (spoken check states);
  group Level/Mute/Solo audibly follow the FD16 workflow.
- Channel + group solo-in-place across main and expander;
  unassigned channels obey channel solo only.
- Direct outputs and poly stems follow group level/mute; returns
  and master FX unaffected.
- Save/reload patch and mixer config: assignments and group
  values restore; pre-group patch loads with unity groups.
- Reset clears assignments and group values; full tab walk ends
  with the groups column, every name specific ("Group 3 Level"…).

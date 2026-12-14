# Crossfire - Accessibility Notes (RackAccess)

## Core Principles

- Standard VCV widgets, params, ports, and menus only. No custom widgets.
- No mouse-only or hidden-gesture-only interactions for important actions.
- All params must be readable by VoiceOver via RackAccess.
- All params must be MIDI-mappable via standard Rack MIDI-Map and ConFlyp-compatible.
- Clear, specific names for every param, port, and menu item.
- Contiguous functional groups in panel layout and RackAccess tab order.
- Every parameter with a meaningful unit displays real values: dB, percentages, Hz, Q, beats, milliseconds, seconds, Center or percent left/right for pan. Normalized values are never read out where a real unit exists.

## Control Naming Convention

Explicit, consistent, 1-based names following FD16 rules. No abbreviations such as Vol, S1, or FX 0.

- `Channel 1 A Input`, `Channel 1 B Input`, `Channel 1 Crossfader`, `Channel 1 Gain`, `Channel 1 Mute`, `Channel 1 Solo`, `Channel 1 Pan`, `Channel 1 Filter Cutoff`
- `Channel 1 Crossfader CV Input`, `Channel 1 Crossfader CV Mode`, `Channel 1 Crossfader CV Amount` (and equivalents for pan and filter cutoff, for every channel)
- `Return 1 Left/Mono Input`, `Return 1 Right Input`, `Return 1 Level`, `Return 1 Mute`
- `Tempo Clock Input`, `Tempo Clock Division`
- `FX 1 Type`, `FX 1 Mix`, `FX 1 Stutter Division`, `FX 1 Delay Feedback CV Mode`, and equivalents for FX 2
- `Selected Channel`, `Selected Channel Filter Type`, `Selected Channel Filter Resonance`, `Selected Channel Phase Invert`
- `Master Compressor`, `Master Warmth Drive`, `Master Level`, `Master Mute`, `Master Output Protection`, `Master DJ Filter`, `Master DJ Filter CV Input`, `Master Crossfader`
- `Master Left Output`, `Master Right Output`, `Polyphonic Recording Out`

## Tab Order Groups (FD16-Style Sequence)

Widget add order in code is the tab order. Groups are contiguous, following the FD16 pattern adapted for Crossfire:

1. **Channels 1 to 8**, each complete and contiguous. Internal channel order:
   - A Input, B Input, Crossfader, Gain, Mute, Solo, Pan, Filter Cutoff
   - Crossfader CV Input, Crossfader CV Mode, Crossfader CV Amount
   - Pan CV Input, Pan CV Mode, Pan CV Amount
   - Filter Cutoff CV Input, Filter Cutoff CV Mode, Filter Cutoff CV Amount
   - Channel N Direct Output (post-pan mono fold-down tap, last stop in the strip)
2. **Returns 1 to 4**, each complete and contiguous: Left/Mono Input, Right Input, Level, Mute.
3. **Tempo Clock Input**, **Tempo Clock Division**, **FX Slot 1 complete**, **FX Slot 2 complete**. Internal slot order:
   - Type, Mix
   - Stutter Division, Stutter Division CV Input/Mode/Amount, Stutter Length, Stutter Length CV Input/Mode/Amount, Stutter Amount, Stutter Amount CV Input/Mode/Amount
   - Delay Time, Delay Feedback, Delay Feedback CV Input/Mode/Amount, Delay Feedback Filter, Delay Dry/Wet CV Input/Mode/Amount
   - Bitcrusher Amount, Bitcrusher Amount CV Input/Mode/Amount
   - Reverse Length
   - DJ Filter
4. **Master and utility section:**
   - Selected Channel, Selected Channel Filter Type, Selected Channel Filter Resonance, Selected Channel Phase Invert
   - Master Compressor, Master Warmth Drive, Master Level, Master Mute, Master Output Protection
   - Master DJ Filter, Master DJ Filter CV Input, Master DJ Filter CV Mode, Master DJ Filter CV Amount
   - Master Crossfader
5. **Outputs:** Master Left Output, Master Right Output, Polyphonic Recording Out.

All effect-type controls for a slot remain in the tab order regardless of the slot's selected type, with stable names. Nothing is hidden or dynamically renamed.

## Selected Channel Details

- The three detail parameters always show the selected channel's stored filter type, resonance, and phase invert.
- Changing Selected Channel loads that channel's values into the detail parameters, so VoiceOver reads the new channel's settings when tabbing to them.
- Editing a detail parameter edits only the selected channel.

## CV Attenuator/Attenuverter UI

Each CV input has three on-panel controls, in this order:

- CV Input port
- CV Mode switch: Off / Attenuator / Attenuverter
- CV Amount knob: 0% to 100%, default 100%

CV groups sit inside their parent group: channel CVs inside each channel, effect CVs inside each FX slot after their parameters, and the master DJ filter CV inside the master section. There is no separate end-of-module CV section.

Behaviour: Off ignores CV. Attenuator responds to positive CV only. Attenuverter responds to bipolar CV centred on 0 V. Amount scales depth. Results are clamped to each target's range.

## Signal Mode (Audio / CV)

- Signal Mode is a whole-instance context-menu check list: Audio (default) or CV. It is saved in patch JSON and mixer config files.
- One instance mixes audio or CV, not both simultaneously. Use separate Crossfire instances in the same patch for separate audio and CV mixing.
- In CV mode, per-channel filters, master compressor, warmth, master DJ filter, and protection bypass automatically, and the Master Clip Light is disabled. Their parameters and CV controls remain in the tab order with stable names and saved values, but those stages are inactive. Accepted trade-off, stated plainly: VoiceOver will announce plausible values for these inert controls with no indication in the readout itself that the stage is bypassed; the user knows from the Signal Mode checklist and from hearing no effect. Stable names/tab order were chosen over dynamic renaming.
- Crossfade, gain, mute, solo, phase invert, pan, returns, master level/mute, master crossfader, and user-selected FX slots remain active in CV mode. There is no protection ceiling in CV mode.
- The current mode is read from the context-menu check list. There is deliberately no mode light, so mode state is never visual-only information.
- Menu-only live state (accepted trade-off under the standard-widgets constraint): master crossfader mode, per-slot delay modes, and per-slot reverse types are context-menu check lists with no panel controls. They are saved in patch JSON and mixer config, and each is announced by its checked menu item.

## No Visual-Only Information

- No VU meters. Level information is available through the level parameters themselves.
- The Master Clip Light is supplementary only. Protection state is a named switch, and master level is a named dB parameter.
- No colour-coded states without text labels. No hover-only tooltips for critical information.
- Tempo state needs no visual indicator: synced features follow global Rack BPM, or the Tempo Clock Input when patched, divided by the Tempo Clock Division selector (default 16ths, so ordinary sequencer clocks need no setting).
- Signal Mode needs no visual indicator: it is a named context-menu check list for the instance, and bypassed-stage parameters remain named controls in tab order.

## Context Menu Accessibility

All context menu items are standard Rack menu items with clear names:

- `Copy selected channel settings`
- `Paste channel settings to selected channel`
- `Copy selected channel to all channels`
- `Reset selected channel to defaults`
- `Reset all channels to defaults`
- `Copy master effects settings`
- `Paste master effects settings`
- `Reset master effects to defaults`
- `Save master effects preset...`
- `Load master effects preset...`
- `Crossfade curve` check list: Linear / Logarithmic / Cut
- `Pan law` check list: Linear / -3 dB / -6 dB
- `Signal Mode` check list: Audio / CV
- `Polyphonic recording out` check list: Off / Master only / Stems only / Returns only / Master, stems, and returns / Master, stems, returns, and effects
- `Master crossfader mode` check list: Dry/Wet / A/B
- `FX 1 Delay Mode` and `FX 2 Delay Mode` check lists: Clock-synced / Free-running
- `FX 1 Reverse Type` and `FX 2 Reverse Type` check lists: Buffer-based / Granular
- `Export mixer config (JSON)...`
- `Import mixer config (JSON)...`
- `Reset mixer config`

File dialogs for presets and config export/import are standard Rack dialogs and are setup operations, not performance-time functions.

## MIDI and ConFlyp Compatibility

- All parameters are standard Rack params, automatically MIDI-mappable via MIDI-Map.
- ConFlyp can target any parameter by its clear, specific name.
- CV inputs are standard Rack inputs: patchable and modulatable.
- Context-menu modes are setup state saved in patch JSON and config files; performance controls remain on-panel parameters.

## Mute and Protection Defaults

- Channel mutes default to **On**. Return mutes default to **On**. Master mute defaults to **Off**.
- Master compressor and warmth default to 0% (off). Master output protection defaults to **On**.
- Every channel crossfader defaults to centre, which is silence for that channel's crossfade. Channels must be unmuted and crossfaded toward A or B to pass audio. This is the locked musical design.

## Panel Layout Considerations

- Single ultra-wide panel, target approximately 80 HP: eight channel columns with returns, tempo/FX, and master sections beside them.
- The ultra-wide panel must not compromise accessibility: standard VCV control sizes only, sufficient spacing, screws at four corners, no overlapping controls. If the grid needs more width to preserve spacing, the panel grows.
- Related controls are grouped visually in the same contiguous groups as the tab order. Nothing essential is hidden behind a mode, effect type selection, or context menu.
- Click-safe smoothing on gain, mute, solo, return, and master level changes prevents level jumps when parameters are adjusted by keyboard, MIDI, or CV.

## What Is NOT Accessibility-Friendly (Avoided)

- Custom-drawn widgets, custom faders, rings, or arcs
- Mouse-only drag gestures or hidden modifier-key combinations
- Visual-only feedback without a corresponding named parameter or switch
- Dynamically renamed shared detail controls whose function changes silently
- Context-menu-only essential performance functions
- Normalized 0 to 1 readouts where a real unit (dB, %, Hz, Q, beats, ms) exists
- Shrinking controls or hiding controls to fit a narrower panel

## Amendment — Channel Groups (2026-12-14)

Group Level/Mute/Solo controls sit in an appended right-hand panel
column tabbing after all existing controls, with specific names
("Group 1 Level", "Group 2 Mute"…); assignment is context-menu
only (setup action, FD16 precedent), while live group level/mute/
solo performance stays on panel switches/knobs. See
`Crossfire_Channel_Groups_Amendment.md` (design only, not queued).

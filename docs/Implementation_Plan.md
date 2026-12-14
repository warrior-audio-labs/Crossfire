# Crossfire - Implementation Plan

This plan implements `docs/Module_Specs.md` exactly. That document is the single source of truth for parameter ranges, defaults, DSP order, and modes. FD16 (`/Users/studiomac/Documents/open code projects/fd16/`) is the reference implementation for shared mixer machinery.

## Phase 1: Project Scaffold

1. Create the Crossfire plugin project from the FD16 project structure (own plugin, own slug, own panel).
2. Create `src/plugin.hpp`, `src/plugin.cpp`, `src/Crossfire.cpp`.
3. Create `res/Crossfire.svg` (panel layout, Phase 7).
4. Create `plugin.json` with plugin slug `Crossfire`, brand/author Warrior Audio Labs, module slug `Crossfire`, version `1.0.0`, licence `GPL-3.0-or-later` (matching FD16, whose functions Crossfire copies; the Airwindows ButterComp2 MIT attribution comment is retained in the copied compressor code).
5. Verify `make -j4 RACK_DIR="$HOME/Rack-SDK"` compiles with an empty module.

## Phase 2: Real-Unit Param Quantities and ID Layout

Register all params, inputs, outputs, and lights per `Module_Specs.md`, following FD16 conventions:

- Stable enum IDs. Once coded, never renumber or repurpose IDs; append only.
- Enum layout aligned with group order: per-channel layout repeated 8 times, returns, FX slots, selected/master, outputs last. Recorded exception: Tempo Clock Division lives in the master parameter enum group but is added to the widget immediately after Tempo Clock Input, before FX 1 — enum order and widget-add order deliberately diverge for this one parameter. IDs remain append-only.
- 1-based user-facing names everywhere (Channel 1-8, Return 1-4, FX 1-2). No abbreviations.
- Copy FD16 quantity classes from `fd16/src/Fd16.cpp`:
  - `GainDbParamQuantity`: -90 to +90 dB, `-inf` at minimum, default 0 dB. Used for channel gain, return level, master level.
  - `PanParamQuantity`: displays `Center` or percent left/right. Used for channel pan.
  - `SelectedChannelQuantity`: displays `Channel N`. Used for Selected Channel.
- Additional quantities following the same pattern:
  - FX Type snap quantity (`Off` / `Stutter` / `Reverse` / `Delay` / `DJ Filter` / `Bitcrusher`) and Selected Channel Filter Type snap quantity (`Low-pass` / `High-pass` / `Band-pass`). These are mandatory: default snap quantities would speak step numbers.
  - Percent quantities (0% to 100%, feedback 0% to 95%) for mixes, amounts, compressor, warmth, CV amounts.
  - Exponential Hz quantities for filter cutoff (20 Hz to 20 kHz) and delay feedback filter (100 Hz to 20 kHz); DJ filter quantity displays `Flat` at centre else `LPF`/`HPF` frequency (integer Hz below 1000, kHz 1 decimal trimmed at or above), sticky at slot and master.
  - Exponential Q quantity for filter resonance (Q 0.7 to Q 10).
  - Beats quantities for stutter length (0.25 to 4 beats exponential, 2 decimals), stutter division (snap 1/4, 1/8, 1/16, 1/32), reverse length (snap beats), and synced delay time (snap beats); labels append `beat` for exactly 1 beat, `beats` otherwise.
  - Dual-mode Delay Time quantity per slot (module + slot reference; every display function switches on the slot's active delay mode read live; underlying value always normalised): Free numeric 1–2000 ms (string integer ms below 1 s, seconds 2 decimals at or above; typed = ms), Synced numeric step 0–12 (string snap label; typed = step index).
  - Channel crossfader quantity: `<round(p × 100)>% A-to-B`, centre exactly `50% A-to-B, silence at centre`.
  - Master crossfader quantity reading the context-menu mode live, with the exact Dry/Wet and A/B strings locked in `Module_Specs.md`, so a mode switch changes the next announcement with no param change.
  - Tempo Clock Division snap quantity displaying Quarter / 8ths / 8th triplet / 16ths / 16th triplet / 32nds / 32nd triplet / 64ths, default 16ths.
- Verify the Rack SDK call for global BPM from the SDK headers during this phase. All tempo-synced features fall back to global Rack BPM when no tempo clock pulses are arriving.
- Add `signalMode` (Audio / CV, default Audio) to context state. It gates the bypasses in Phase 3 and is saved in patch JSON and mixer config files.

## Phase 3: Module State and Core DSP

Define `Crossfire : Module` with a `process()` override. No allocations in the audio thread; all buffers are allocated once at construction and resized only in `onSampleRateChange`.

State:

- Per-channel smoothed gain states (channel gain + mute/solo combined), initialized to current targets.
- Per-return smoothed gain states (level + mute combined).
- Master smoothed gain state (level + mute combined).
- Per-channel stored filter type, resonance Q, and phase invert arrays.
- TPT state-variable filter state: 1 mono instance per channel, 2 stereo-linked instances per DJ filter (FX 1, FX 2, master). Warning from the shared-port sweep (2026-12-09): the port's original TPT integrator equations were garbled (passband attenuated about 20 dB with weak slopes) and were replaced there by verified RBJ biquads. Implement Crossfire's native TPT filters from correct reference equations and verify with a frequency-response test (unity passband, correct slopes and resonance peak); do not copy the port's former `TptFilterState` equations.
- Master compressor state adapted from FD16 ButterComp2 (`fd16/src/Fd16.cpp`, `processMasterCompressor`), retaining the Airwindows MIT attribution comment.
- Per-slot effect state: delay lines (max 2 seconds per side), feedback filter state, bitcrusher hold counters, stutter capture/repeat buffer and counters, reverse capture buffer and playhead, granular shuffle state with a per-instance seeded RNG state.
- Tempo state: global BPM fallback, last edge time, last clock interval, held derived BPM with validity (age at most twice the last interval), and the Tempo Clock Division selector value (pulses per beat 1, 2, 3, 4, 6, 8, 12, 16; default 4 = 16ths).
- Session clipboards for channel settings and master effects settings. Not saved to JSON.
- Context state: signal mode, crossfade curve, pan law, recording mode, master crossfader mode, per-slot delay modes, per-slot reverse types, per-slot stored delay times (free-running ms and synced step, separately).

Implement, following `Module_Specs.md` DSP order exactly:

1. Sanitized input reads with mono-duplication handling for single-input returns.
2. Channel crossfade with the three global curves. Centre silence, one active source.
3. Channel smoothed gain, phase invert, mono state-variable biquad filter, pan law, solo-in-place gating exactly as FD16 (any Solo switch counts even if its channel is muted, so a muted-plus-soloed channel silences all channels). In CV mode, bypass the channel filter only; all other channel stages remain active. After pan, write the channel direct output as the `(L + R) × 0.5` fold-down of the panned stereo signal (sanitized; silent when the smoothed gain target is 0).
4. Return summing with smoothed gain.
5. Serial FX slots with per-slot dry/wet mix.
6. Master crossfader tap selection (Dry/Wet or A/B) with equal-power blend.
7. Master compressor (FD16 adaptation, 0.2 / 5 scaling), warmth (FD16 tanh, 1/5 / 5 scaling), master DJ filter, smoothed master level/mute, protection last (`10 * tanh(x / 10)`). In CV mode, bypass compressor, warmth, master DJ filter, and protection; smoothed level/mute still applies. FX slots and the master crossfader remain active in both modes.
8. Master L/R outputs, clip light at ≥9.5 V absolute on either final output in Audio mode only (disabled in CV mode; with Protection Off it stays on above 9.5 V as output passes 10 V), polyphonic recording output per locked mode and tap definitions. In CV mode there is no protection ceiling; summed CV can exceed ±10 V.
9. Sanitize every output.

Click-safe smoothing is unified: coefficient `clamp(args.sampleTime * 50, 0, 1)` (about 20 ms) toward target for every continuous audio-affecting position — channel/master crossfader effective positions, pan effective positions, filter/DJ cutoffs (log domain), slot Mix values, and combined channel gain+mute+solo, return level+mute, and master level+mute gains, with target linear gain `dB ≤ −90 ? 0 : 10^(dB/20)` gated by mute/solo and recurrence `state += (target − state) × coefficient`. Discrete switches apply immediately except mute/solo through the smoothed gain. Master crossfader mode switches change taps immediately with the smoothed blend state retained and no inter-mode crossfade. Smoothed states initialise to their current targets at construction, load, import, and reset — do not copy FD16's reset-to-1.0 pattern (`Fd16.cpp:661-663`), which would burst here because Crossfire mutes default On. Compressor copies `processMasterCompressor` (`Fd16.cpp:250`) with its state reset (`Fd16.cpp:634`) and ×0.2/×5 scaling; warmth copies `applyWarmth` (`Fd16.cpp:671-680`) with ÷5/×5 scaling.

## Phase 4: CV System

Implement one helper used by every CV target:

- `s = clamp(cv / 10, -1, 1)`, scaled by the amount knob value.
- Off: no modulation. Attenuator: positive part only. Attenuverter: bipolar.
- Add the scaled delta to the target's normalized position and clamp:
  - Crossfader, mixes, amounts, feedback: position 0 to 1.
  - Pan, DJ filters: position -1 to 1.
  - Filter cutoffs: normalized log-frequency position.
  - Stutter length: normalized log-beats position.
  - Stutter division: position over its snap steps, rounded to the nearest step after modulation.
- Targets: channel crossfader/pan/filter cutoff, master DJ filter, delay dry/wet (slot Mix), delay feedback, bitcrusher amount, stutter division/length/amount.
- No CV anywhere else. In particular: no reverse length CV, no slot DJ filter CV, no delay time CV, no master crossfader CV, no warmth/compressor CV.
- In CV Signal Mode, filter cutoff CV and master DJ filter CV are inactive because their targets are bypassed. All other CV targets remain active with unchanged semantics.

## Phase 5: Tempo and Effects Detail

Tempo:

- Global Rack BPM by default.
- Tempo Clock Input standard Schmitt rising edges (channel 1 only) implementing the locked suite state machine in `Module_Specs.md`: first edge time-only, held derived BPM = clamp(60 / (interval × pulses per beat), 30, 300), valid while age ≤ twice the last interval, gap intervals (longer than twice the previous) discarded, division changes recompute from the last interval, unpatch clears derived state, no glitch filter in v1. Effective BPM clamped 30–300 from either source (zero/non-finite global = 120), pushed per block via `setTempo`; native synced delay retaps per sample. Division selector defaults to 16ths.
- Used by stutter division/length, synced delay time, and reverse length.

Stutter and Reverse (vendored shared port v3, pinned `kFxRackPortVersion = 3`):

- Do not implement natively. Vendor `FxRackPort.hpp/.cpp` from `/Users/studiomac/Documents/open code projects/Electribe FX Rack Port/` and use port IDs `stutter` (zero-based type 16) and `reverse` (zero-based type 17) for the two master FX slots. Conversions and adopted port behaviours (first-capture dry, snapshot buffers, Hann grains, seeded shuffle) are locked in `Module_Specs.md` Master Effects.
- Interface: `prepare` only on the UI thread (pending-prepare flag set during `process()`, drained in widget `step()` under the data lock, never allocating on the audio thread); `setTempo(effectiveBpm)` once per process block; `setParams(portType, edit1, edit2, edit3)` per block after preparation; `retrigger()` never called. Port ×0.2/×5 scaling is net unity for these types (CV mode preserved).

Delay (native Crossfire implementation):

- Stereo independent delay lines allocated for 8 seconds per side (4 beats at 30 BPM) at construction/sample-rate change on the UI thread. Linear-interpolated taps; synced time retaps continuously per sample from effective BPM; time/BPM changes move the read position immediately. No limiter.
- Delay Time parameter position is converted by mode: free-running exponential 1 ms to 2 s, synced snap beats converted through current BPM.
- Free-running milliseconds and synced step are stored separately per slot. When the per-slot delay mode changes in the context menu, load the stored time for the new mode into the Delay Time parameter. While running, write the parameter position back to the active mode's store.
- Feedback filter is a one-pole low-pass in the feedback path only, per side: delayed output → one-pole (coefficient `1 − exp(−2πfc/sampleRate)`) → × feedback amount → added to the input written into the line. Wet tap is the unfiltered delayed signal.

Bitcrusher (native Crossfire implementation):

- Amount 0 to 1. Bits = round(16 − 15 × amount) clamped 1 to 16. Divisor = 2^round(amount × 5) (powers of two only: 1, 2, 4, 8, 16, 32; thresholds at amount 0.1, 0.3, 0.5, 0.7, 0.9).
- Quantisation with 10 V full-scale reference: `y = clamp(x/10, −1, 1)`, `levels = 2^(bits−1)`, out = `round(y × levels)/levels × 10`. Zero-order hold per side with independent float phase counters (increment per sample, requantise when phase reaches divisor).

Reverse: implemented by the same vendored port contract as Stutter above (port ID `reverse`); no native implementation. Buffer-based and Granular modes, snapshot capture, Hann-windowed shuffled grains, and the per-processor seeded shuffle all follow the vendored port code and `docs/Effect_Detail.md` there.

DJ filter (slot and master, native Crossfire implementation):

- Stereo-linked state-variable biquad pair (RBJ morph, as built), fixed Q 0.707. Filter always processes (state stays current); output is dry only at exact centre. No dead zone.
- Left: low-pass 20 kHz down to 20 Hz exponentially by distance from centre. Right: high-pass 20 Hz up to 20 kHz exponentially. Cutoff smoothed in log domain per sample, coefficient `clamp(sampleTime × 50, 0, 1)`.
- Channel filters (step 3 above): band-pass tap divided by Q (unity peak gain); cutoff smoothed in log domain with the same coefficient.

Master crossfader:

- Taps: dry = pre-FX sum, FX1 out, FX2 out. Dry/Wet mode blends dry against FX2 out. A/B mode blends FX1 out against FX2 out. Equal-power cos/sin gains. Placed after FX slots, before the compressor.

Selected channel sync (in `process()`, before DSP):

- Tracker algorithm (locked, replaces any save-first/load-first prose): trackers `lastSelectedChannel` (init unset), last type (int), last resonance (float), last phase invert (int). Selection changed: set module selected channel first, `setValue` detail params from stored arrays, set trackers to loaded values, return with no write-back. Selection unchanged: compare each detail param to its tracker (sanitise non-finite to tracker) and store differences into the selected channel's arrays. DSP reads stored arrays for all channels, never detail params directly.
- Reset trackers to unset at construction, in `dataFromJson()`/config import after stored arrays load and detail params are overwritten (stored arrays are authority), and in `onReset()`. Paste-to-selected writes dedicated params + stored arrays + detail params + trackers; copy-to-all forces a sync write-back under the lock first, then reads stored arrays.
- Delay-mode sync per FX slot uses the same tracker pattern: menu mode switch is the sole actor (write param to old store, flip flag, set param from new store, update trackers); `process()` writes param changes to the active store only; every load path overwrites the Delay Time param from the active store with both stored times as authority and trackers reset. Construction: stored free 375 ms / synced 1 beat per slot, active synced, Delay Time param at the synced 1-beat position.

## Phase 6: Widget and Panel Layout

`CrossfireWidget` construction, screws at four corners, standard-size controls only.

Tab/order-of-widget-addition follows the FD16-style group sequence locked in `Accessibility_Notes.md`:

1. Channels 1-8, each complete and contiguous (A input, B input, Crossfader, Gain, Mute, Solo, Pan, Filter Cutoff, then Crossfader CV, Pan CV, Filter CV trios as Input, Mode, Amount, then Channel N Direct Output last in the strip).
2. Returns 1-4, each complete (Left/Mono Input, Right Input, Level, Mute).
3. Tempo Clock Input, Tempo Clock Division knob, then FX Slot 1 complete, then FX Slot 2 complete (Type, Mix, then Stutter, Delay, Bitcrusher, Reverse, DJ Filter groups with their CV trios after their parameters, in the internal order from `Accessibility_Notes.md`).
4. Master and utility: Selected Channel, Filter Type, Resonance, Phase Invert, Master Compressor, Master Warmth, Master Level, Master Mute, Master Protection, Master DJ Filter with CV trio, Master Crossfader.
5. Outputs: Master Left, Master Right, Polyphonic Recording Out.

Panel:

- Single ultra-wide panel, target approximately 80 HP, eight channel columns with returns, FX, and master sections beside them (one direct output jack per channel strip). Standard VCV control sizes. Spacing is preserved for accessibility; if the grid needs more width, the panel grows instead of shrinking controls or hiding any control.
- Record the final exact HP in `Module_Specs.md` once the SVG grid is drawn.
- SVG widget coordinates must match the positions in code exactly.

## Phase 7: Context Menu

Standard Rack menu items only, following FD16 patterns, in this order:

1. Copy selected channel settings
2. Paste channel settings to selected channel
3. Copy selected channel to all channels
4. Reset selected channel to defaults
5. Reset all channels to defaults
6. Copy master effects settings
7. Paste master effects settings
8. Reset master effects to defaults
9. Save master effects preset...
10. Load master effects preset...
11. Crossfade curve check list (Linear / Logarithmic / Cut)
12. Pan law check list (Linear / -3 dB / -6 dB)
13. Signal Mode check list (Audio / CV)
14. Polyphonic recording out check list (six locked modes, exact menu wording from `Module_Specs.md`)
15. Master crossfader mode check list (Dry/Wet / A/B)
16. FX 1 Delay Mode check list (Clock-synced / Free-running)
17. FX 2 Delay Mode check list (Clock-synced / Free-running)
18. FX 1 Reverse Type check list (Buffer-based / Granular)
19. FX 2 Reverse Type check list (Buffer-based / Granular)
20. Export mixer config (JSON)...
21. Import mixer config (JSON)...
22. Reset mixer config

Changing a delay mode writes the current Delay Time position into the old mode's store, flips the mode, loads the new mode's stored time into the Delay Time parameter, and updates that slot's sync trackers (locked delay-sync actor rule). Changing Signal Mode clears channel filter, master DJ filter, and compressor transient state so stale audio state cannot burst into the output after switching. Clipboard paste actions do nothing when their clipboard is empty. Undo (locked): paste/copy-to-all/reset channel, effects and mixer actions, config import, and preset load each create one `history::ModuleChange` before applying; synchronisation `setValue` calls create no history.

## Phase 8: JSON Save/Load, Presets, and Reset

- `dataToJson()`: all custom state from `Module_Specs.md` under the locked patch-JSON keys/encodings there (signalMode, curve, panLaw, recordingMode, masterXfaderMode, filterType/filterQ/phaseInvert arrays, delayMode, reverseType, storedDelayFreeMs, storedDelaySyncedStep). Parameter values are saved by Rack automatically.
- `dataFromJson()`: clamp everything, overwrite selected-channel detail params and both Delay Time params from the stored arrays (stored arrays are authority), reset all sync trackers to unset, initialize smoothed gains to current targets, clear DSP transient state, clear both clipboards. Invalid partial data falls back to defaults field by field.
- `onReset()` / Reset mixer config: restore every parameter and custom state to the locked defaults, clear clipboards and DSP state.
- Master effects presets: file-dialog JSON wrapper (`plugin`/`module` Crossfire, `formatVersion` exactly 1, `kind: "masterEffectsPreset"`) with `params` restricted to FX slot parameters keyed by decimal ParamId and `data` restricted to delayMode/reverseType/storedDelayFreeMs/storedDelaySyncedStep for both slots. Default filename `crossfire-master-effects-preset.json`. Load validates identification and kind strictly (mismatch rejected unchanged), clamps all values, keeps current values for missing fields, overwrites Delay Time params from active stores, resets delay sync trackers, and clears only the FX slots' transient state (delay lines, buffers).
- Mixer config export/import: wrapper root (`plugin`/`module` Crossfire, `formatVersion` exactly 1, no `kind`) with `params` (all 164 params keyed by decimal ParamId index, exported by generic ParamId iteration) and `data` (exact patch schema). Default filename `crossfire-mixer-config.json`. Import validates strictly (exact identification, version exactly 1, wrapped root required; higher versions and raw objects rejected unchanged, deliberately diverging from FD16 code), ignores unknown fields, keeps current values for missing fields, clamps all values, then performs the same refresh as `dataFromJson()`. Rack built-in presets are supported (params + `dataToJson` captured automatically) and get a round-trip test.

## Phase 9: Debug and Stability Sweep

- No audio-thread allocations. Native buffers are allocated at construction and in `onSampleRateChange` only; vendored-port processor buffers are allocated by UI-thread `prepare` drains (pending-prepare flags from `process()`), never on the audio thread. On sample-rate change: native delay buffers reallocated and cleared, port processors reprepared, TPT filter states zeroed, compressor state retained (its overallscale adapts), and smoothed gain/crossfader/pan states retained. No delay tails survive a sample-rate change. All inputs are mono (channel 1 only from polyphonic cables; Tempo Clock Input channel 1 only).
- Every parameter, CV result, and stored value clamped to range on read, on load, and on paste/import.
- Every audio output sanitized (no NaN or Inf).
- Filter, compressor, delay feedback, and bitcrusher states stable at all knob extremes and at 44.1 kHz to 192 kHz sample rates.
- Delay feedback ceiling 95% prevents runaway buildup.
- Selected-channel synchronization cannot overwrite the newly selected channel with the previous channel's values.
- Tempo derivation is clamped and positive-interval only, valid while age ≤ twice the last interval with gap discard; v1 has no glitch/median filter, so one spurious pulse moves tempo for one interval before the next honest interval restores it.
- JSON load and imports never crash on missing, mistyped, or out-of-range fields.

## Phase 10: Accessibility Review

- Real-unit readouts verified for every parameter with a meaningful unit, using RackAccess-facing display strings.
- Widget add order matches the locked FD16-style group sequence and internal orders in `Accessibility_Notes.md` exactly.
- Panel layout groups related controls contiguously and visually; no control is hidden for any effect type or mode.
- Standard Rack widgets only. No custom widgets, no mouse-only gestures, no hidden modifier combinations.
- Context menu items are standard named Rack menu items. Check lists announce their current selection, including Signal Mode (Audio / CV) for the instance.
- In CV mode, bypassed-stage parameters remain present and saved but inactive. Their names and tab positions do not change.
- Every parameter is a standard Rack param: MIDI-mappable via MIDI-Map and ConFlyp-compatible.
- Mute defaults: channels On, returns On, master Off. Protection default On.

## Phase 11: Compile and Test Build

1. `make -j4 RACK_DIR="$HOME/Rack-SDK"` - verify clean compile.
2. `make dist RACK_DIR="$HOME/Rack-SDK"` - create test build.
3. Package and install only with user permission. Test build filenames carry no build number, per project convention.

## Estimated Counts

- Parameters: per-channel 12 × 8 = 96, selected channel 4, returns 2 × 4 = 8, master 10 (including Tempo Clock Division), FX slots 23 × 2 = 46. Total 164.
- Inputs: channel A/B 16 + channel CV 24 + returns 8 + tempo clock 1 + master DJ CV 1 + FX CV 12 = 62.
- Outputs: 11 (Master Left, Master Right, Polyphonic Recording, Channel 1-8 Direct). Lights: 1 (master clip).

## Files to Create

- `Crossfire/src/Crossfire.cpp` - module logic + widget
- `Crossfire/src/plugin.cpp` - plugin entry
- `Crossfire/src/plugin.hpp` - plugin header
- `Crossfire/res/Crossfire.svg` - panel layout
- `Crossfire/Makefile` - build file
- `Crossfire/plugin.json` - plugin manifest
- `Crossfire/src/FxRackPort.hpp`, `Crossfire/src/FxRackPort.cpp` - vendored shared port v3 snapshot (pinned, `kFxRackPortVersion = 3`; used only for Stutter and Reverse)
- `Crossfire/README.md` - project overview
- `Crossfire/docs/Project_Goals_and_Constraints.md`
- `Crossfire/docs/Module_Specs.md`
- `Crossfire/docs/Implementation_Plan.md`
- `Crossfire/docs/Accessibility_Notes.md`

## Testing Checklist

- [ ] Module loads in VCV Rack without errors
- [ ] All 8 channels crossfade mono A to mono B with silence at centre on all three curves
- [ ] Crossfade curve governs all channels globally and defaults to Linear
- [ ] Gain ranges -90 to +90 dB with -inf at minimum; channel mutes default On
- [ ] Solo-in-place works with FD16 semantics (muted-plus-soloed channel silences all channels), transitions are click-safe, and reset/load shows no full-level burst from smoothed gains
- [ ] Pan works in all three pan laws, centre behaviour matches the locked definitions, default Linear
- [ ] Per-channel filter type, cutoff (20 Hz to 20 kHz), resonance Q, and phase invert edit only the selected channel and persist per channel
- [ ] Channel direct outputs carry the post-pan mono fold-down: full level at centre pan (Linear), half level at hard left/right, silent when muted/solo-excluded, filter bypassed in CV mode with pan/gain still applying, and no effect on master sum or recording modes
- [ ] Native TPT filters pass a frequency-response sanity test (unity low/high-pass passbands, correct slopes, band-pass peak near unity after /Q scaling, DJ filter sweeps both directions) before any listening test
- [ ] Returns sum into master, mono either-input centres, mutes default On, transitions click-safe
- [ ] Master chain order: sum, FX 1, FX 2, master crossfader, compressor, warmth, DJ filter, level/mute, protection
- [ ] Signal Mode defaults to Audio; in CV mode channel filters, compressor, warmth, master DJ filter, and protection are bypassed, the clip light is off, and crossfade/gain/pan/mute/solo/returns/level and selected FX still work on CV signals
- [ ] Switching between Signal Modes produces no burst from stale filter or compressor state, and separate Audio and CV instances coexist in one patch
- [ ] Compressor and warmth default off and behave as in FD16; protection defaults on and catches boosted master levels
- [ ] Master DJ filter sweeps Flat/LPF/HPF correctly with and without CV in all three CV modes
- [ ] Master crossfader Dry/Wet and A/B modes blend correctly, default Dry/Wet at full wet
- [ ] Stutter runs continuously with no gate or switch; division, length, and amount behave as locked; all three CVs work
- [ ] Delay free-running and synced times, separate stored values per mode, feedback to 95%, feedback filter, dry/wet CV on Mix
- [ ] Bitcrusher amount mapping from pristine to 1-bit/32x reduction, with CV
- [ ] Reverse buffer-based and granular modes, length steps in beats, no CV
- [ ] Slot DJ filter sweeps correctly, no CV, per slot
- [ ] Tempo clock input overrides global BPM for stutter, synced delay, and reverse; fallback works when unpatched
- [ ] All CV inputs work in Off, Attenuator (positive only), and Attenuverter (bipolar) modes with amount scaling and clamping
- [ ] Recording output produces the exact voice count and layout for all six modes, default Master only
- [ ] Context menu: channel copy/paste/to-all, channel resets, effects copy/paste/reset, effect preset save/load, all check lists, export/import/reset
- [ ] Synced delay exceeds 2 seconds at low BPM (4 beats at 30 BPM) without buffer overrun; tempo glitch, stop/fallback window, gap discard, and division-change recompute behave per the locked state machine
- [ ] Patch load with Selected Channel other than 1 does not corrupt Channel 1 stored values (tracker safety); paste-channel round-trip including detail params; master-effects preset round-trip preserves the inactive delay mode's stored time
- [ ] Sample-rate change mid-effect reallocates/reprepares with no crash and no surviving delay tails; centre snap reaches silence/Flat/pan centre by 7-bit MIDI steps; selector-change announcement test confirms detail readouts follow Selected Channel in RackAccess
- [ ] VoiceOver CV-mode walkthrough: bypassed-stage params announce values while inactive, mode read from checklist, active stages work on CV
- [ ] Patch JSON save/load preserves all custom state; import tolerates missing/unknown/out-of-range fields; Rack built-in preset save/load round-trips params and custom state
- [ ] RackAccess tabs through controls in the locked FD16-style sequence with contiguous groups
- [ ] VoiceOver reads real-unit values for every parameter (dB, %, Hz, Q, beats, ms/s, Center/percent pan)
- [ ] MIDI-Map can map all parameters and ConFlyp can target all parameters by name
- [ ] Channel Groups amendment (when authorised): 12 appended group params, post-fader group gain/mute + combined solo-in-place, expander message group fields, `channelGroups[16]` JSON + mixer-config round-trip, panel widening + audit, pre-group patch loads at unity — see `Crossfire_Channel_Groups_Amendment.md` (design ready, NOT queued yet by owner instruction)

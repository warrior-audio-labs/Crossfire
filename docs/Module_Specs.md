# Crossfire - Module Specifications

## Module Identity

- **Plugin:** Crossfire
- **Brand:** Warrior Audio Labs
- **Module slug:** Crossfire
- **Model:** Crossfire
- **Panel size:** Single ultra-wide panel, target approximately 80 HP. Standard VCV control sizes only. If the layout grid needs more width to preserve accessible spacing, the panel grows rather than controls shrinking or being hidden. Final exact HP is recorded after the SVG layout is drawn.
- **Status:** Implemented, swept, and compiled 2026-12-09 from these specs; packaged as `Crossfire-mac-arm64.vcvplugin` in the Crossfire test-builds folder and clean-installed into Rack's `plugins-mac-arm64/Crossfire` folder at user request. Panel as built: 123 HP wide (1845 px widget units), channel strips left, returns/tempo centre, FX slots right, master row along the bottom. **Crossfire Expander (added 2026-12-10):** companion module placed immediately right of Crossfire adding channels 9-16 with full strips, direct outputs, and its own selected-channel filter editor; curve, pan law, and Signal Mode come from the main module via expander messages, and expander channel sums/stems fold into the main master bus before returns and FX slots with combined solo-in-place. Without a linked expander, Crossfire behaves exactly as before.

## Channels and Returns

- **Channels:** 8
- **Inputs per channel:** 2 mono inputs, A and B, crossfaded to a mono signal and then panned to stereo. Channels are not stereo-pair inputs.
- **Returns:** 4 stereo returns, left/mono plus right input each. No pan, filter, phase invert, or solo on returns.
- **Master effects slots:** 2, serial.
- **Per-channel sends:** None. Out of scope by decision.
- **Per-channel direct outputs:** 8 mono taps, one per channel, tapped post-pan as the `(L + R) × 0.5` fold-down of that channel's panned stereo signal (after crossfade, smoothed gain/mute/solo, phase invert, filter in Audio mode, and pan; in CV mode the filter is bypassed). Always on, no switch. This is in addition to the recording stems, whose definitions are unchanged.
- **Signal modes:** Each instance has a global Audio/CV Signal Mode (context menu, default Audio). One instance is used for audio mixing or for CV mixing, not both simultaneously. Use separate Crossfire instances in the same patch for separate audio and CV mixing.

## Real-Unit Parameter Rule

All parameters with a meaningful unit display real values: dB, percentages, Hz, Q, beats, milliseconds, seconds, and step values. Normalized 0 to 1 values are internal implementation details only and are never the default or the VoiceOver readout where a real unit exists.

## Parameter IDs

### Per-Channel Parameters (repeated for channels 1-8)

| Param ID | Type | Range (displayed) | Default | Name | Description |
|---|---|---|---|---|---|
| `CH_X_CROSSFADE` | RoundBlackKnob | 0% to 100% A-to-B position | 50% | Channel X Crossfader | A at 0%, B at 100%, silence at 50% |
| `CH_X_GAIN` | GainDbParamQuantity | -90 to +90 dB | 0 dB | Channel X Gain | Channel trim, -inf at minimum |
| `CH_X_MUTE` | CKSS | Off / On | On | Channel X Mute | Mute channel |
| `CH_X_SOLO` | CKSS | Off / On | Off | Channel X Solo | Solo channel, solo-in-place |
| `CH_X_PAN` | RoundBlackKnob | 100% left to 100% right | Center | Channel X Pan | Stereo pan of the mono channel signal |
| `CH_X_FILTER_CUTOFF` | RoundBlackKnob | 20 Hz to 20 kHz, exponential | 20 kHz | Channel X Filter Cutoff | Mono channel filter cutoff |
| `CH_X_CROSSFADE_CV_MODE` | CKSSThree | Off / Attenuator / Attenuverter | Off | Channel X Crossfader CV Mode | Crossfader CV behaviour |
| `CH_X_CROSSFADE_CV_AMOUNT` | RoundBlackKnob | 0% to 100% | 100% | Channel X Crossfader CV Amount | Crossfader CV depth |
| `CH_X_PAN_CV_MODE` | CKSSThree | Off / Attenuator / Attenuverter | Off | Channel X Pan CV Mode | Pan CV behaviour |
| `CH_X_PAN_CV_AMOUNT` | RoundBlackKnob | 0% to 100% | 100% | Channel X Pan CV Amount | Pan CV depth |
| `CH_X_FILTER_CV_MODE` | CKSSThree | Off / Attenuator / Attenuverter | Off | Channel X Filter Cutoff CV Mode | Filter cutoff CV behaviour |
| `CH_X_FILTER_CV_AMOUNT` | RoundBlackKnob | 0% to 100% | 100% | Channel X Filter Cutoff CV Amount | Filter cutoff CV depth |

### Selected Channel Parameters

Stored separately for each channel and loaded into these parameters for the selected channel.

| Param ID | Type | Range (displayed) | Default | Name | Description |
|---|---|---|---|---|---|
| `SEL_CHANNEL` | RoundBlackSnapKnob | Channel 1 to Channel 8 | Channel 1 | Selected Channel | Channel whose filter details are edited |
| `SEL_FILTER_TYPE` | RoundBlackSnapKnob | Low-pass / High-pass / Band-pass | Low-pass | Selected Channel Filter Type | Filter type for the selected channel |
| `SEL_FILTER_RESONANCE` | RoundBlackKnob | Q 0.7 to Q 10, exponential | Q 2.7 | Selected Channel Filter Resonance | Resonance for the selected channel |
| `SEL_PHASE_INVERT` | CKSS | Off / On | Off | Selected Channel Phase Invert | Phase invert for the selected channel |

### Return Parameters (repeated for returns 1-4)

| Param ID | Type | Range (displayed) | Default | Name | Description |
|---|---|---|---|---|---|
| `RET_X_LEVEL` | GainDbParamQuantity | -90 to +90 dB | 0 dB | Return X Level | Return level into the master sum |
| `RET_X_MUTE` | CKSS | Off / On | On | Return X Mute | Mute return |

### Master Parameters

| Param ID | Type | Range (displayed) | Default | Name | Description |
|---|---|---|---|---|---|
| `MASTER_COMPRESSOR` | RoundBlackKnob | 0% to 100% | 0% | Master Compressor | One-knob ButterComp2 adaptation from FD16 |
| `MASTER_WARMTH` | RoundBlackKnob | 0% to 100% | 0% | Master Warmth Drive | Tanh saturation from FD16 |
| `MASTER_LEVEL` | GainDbParamQuantity | -90 to +90 dB | 0 dB | Master Level | Final master gain, -inf at minimum |
| `MASTER_MUTE` | CKSS | Off / On | Off | Master Mute | Mute master |
| `MASTER_PROTECTION` | CKSS | Off / On | On | Master Output Protection | Tanh soft limiting from FD16, applied last |
| `MASTER_DJ_FILTER` | RoundBlackKnob | Flat / LPF Hz / HPF Hz | Flat | Master DJ Filter | Combined low-pass/high-pass stereo filter |
| `MASTER_DJ_FILTER_CV_MODE` | CKSSThree | Off / Attenuator / Attenuverter | Off | Master DJ Filter CV Mode | Master DJ filter CV behaviour |
| `MASTER_DJ_FILTER_CV_AMOUNT` | RoundBlackKnob | 0% to 100% | 100% | Master DJ Filter CV Amount | Master DJ filter CV depth |
| `MASTER_CROSSFADER` | RoundBlackKnob | 0% to 100%, mode-dependent display | 100% | Master Crossfader | Dry/Wet or FX 1/FX 2 blend after the FX slots |
| `TEMPO_CLOCK_DIVISION_PARAM` | RoundBlackSnapKnob | Quarter / 8ths / 8th triplet / 16ths / 16th triplet / 32nds / 32nd triplet / 64ths | 16ths | Tempo Clock Division | Pulses per beat of the Tempo Clock Input for derived BPM calculation (1, 2, 3, 4, 6, 8, 12, 16 pulses per beat) |

### Master Effect Slot Parameters (FX 1 and FX 2, dedicated per slot)

All effect types have their own dedicated knobs on every slot, whether or not that effect type is currently selected.

| Param ID | Type | Range (displayed) | Default | Name | Description |
|---|---|---|---|---|---|
| `FX_X_TYPE` | RoundBlackSnapKnob | Off / Stutter / Reverse / Delay / DJ Filter / Bitcrusher | Off | FX X Type | Effect type for this slot |
| `FX_X_MIX` | RoundBlackKnob | 0% to 100% | 50% | FX X Mix | Dry/wet mix for this slot |
| `FX_X_STUTTER_DIVISION` | RoundBlackSnapKnob | 1/4, 1/8, 1/16, 1/32 beat | 1/16 beat | FX X Stutter Division | Size of the repeating audio slice, in beats |
| `FX_X_STUTTER_LENGTH` | RoundBlackKnob | 0.25 to 4 beats, exponential | 1 beat | FX X Stutter Length | How long a captured slice repeats before a new slice is captured |
| `FX_X_STUTTER_AMOUNT` | RoundBlackKnob | 0% to 100% | 100% | FX X Stutter Amount | How strongly the repeating slice replaces the dry signal |
| `FX_X_STUTTER_DIV_CV_MODE` | CKSSThree | Off / Attenuator / Attenuverter | Off | FX X Stutter Division CV Mode | Division CV behaviour |
| `FX_X_STUTTER_DIV_CV_AMOUNT` | RoundBlackKnob | 0% to 100% | 100% | FX X Stutter Division CV Amount | Division CV depth |
| `FX_X_STUTTER_LEN_CV_MODE` | CKSSThree | Off / Attenuator / Attenuverter | Off | FX X Stutter Length CV Mode | Length CV behaviour |
| `FX_X_STUTTER_LEN_CV_AMOUNT` | RoundBlackKnob | 0% to 100% | 100% | FX X Stutter Length CV Amount | Length CV depth |
| `FX_X_STUTTER_AMT_CV_MODE` | CKSSThree | Off / Attenuator / Attenuverter | Off | FX X Stutter Amount CV Mode | Amount CV behaviour |
| `FX_X_STUTTER_AMT_CV_AMOUNT` | RoundBlackKnob | 0% to 100% | 100% | FX X Stutter Amount CV Amount | Amount CV depth |
| `FX_X_DELAY_TIME` | RoundBlackKnob | Free-running: 1 ms to 2 s. Synced: snap beats | Free 375 ms / Synced 1 beat | FX X Delay Time | Delay time, mode-dependent display, stored separately per mode |
| `FX_X_DELAY_FEEDBACK` | RoundBlackKnob | 0% to 95% | 30% | FX X Delay Feedback | Delay feedback amount |
| `FX_X_DELAY_FEEDBACK_CV_MODE` | CKSSThree | Off / Attenuator / Attenuverter | Off | FX X Delay Feedback CV Mode | Feedback CV behaviour |
| `FX_X_DELAY_FEEDBACK_CV_AMOUNT` | RoundBlackKnob | 0% to 100% | 100% | FX X Delay Feedback CV Amount | Feedback CV depth |
| `FX_X_DELAY_FEEDBACK_FILTER` | RoundBlackKnob | 100 Hz to 20 kHz, exponential | 20 kHz | FX X Delay Feedback Filter | High-cut on delay repeats |
| `FX_X_DELAY_DRYWET_CV_MODE` | CKSSThree | Off / Attenuator / Attenuverter | Off | FX X Delay Dry/Wet CV Mode | Modulates this slot's Mix knob when the slot is Delay |
| `FX_X_DELAY_DRYWET_CV_AMOUNT` | RoundBlackKnob | 0% to 100% | 100% | FX X Delay Dry/Wet CV Amount | Delay dry/wet CV depth |
| `FX_X_BITCRUSHER_AMOUNT` | RoundBlackKnob | 0% to 100% | 25% | FX X Bitcrusher Amount | Combined bit-depth and sample-rate reduction |
| `FX_X_BITCRUSHER_CV_MODE` | CKSSThree | Off / Attenuator / Attenuverter | Off | FX X Bitcrusher Amount CV Mode | Bitcrusher amount CV behaviour |
| `FX_X_BITCRUSHER_CV_AMOUNT` | RoundBlackKnob | 0% to 100% | 100% | FX X Bitcrusher Amount CV Amount | Bitcrusher amount CV depth |
| `FX_X_REVERSE_LENGTH` | RoundBlackSnapKnob | 1/16, 1/8, 1/4, 3/8, 1/2, 3/4, 1, 2, 4 beats | 1 beat | FX X Reverse Length | Captured audio window length, in beats. No CV. |
| `FX_X_DJ_FILTER` | RoundBlackKnob | Flat / LPF Hz / HPF Hz | Flat | FX X DJ Filter | Slot DJ filter. No CV. |

Delay synced snap beat values: 1/32, 1/16, 1/8, 3/16, 1/4, 3/8, 1/2, 3/4, 1, 1.5, 2, 3, 4 beats.

Quantity classes for FX and filter selectors (locked): FX Type snap quantity labels are exactly `Off`, `Stutter`, `Reverse`, `Delay`, `DJ Filter`, `Bitcrusher`; Selected Channel Filter Type labels are exactly `Low-pass`, `High-pass`, `Band-pass`. Delay Time uses a dual-mode quantity per slot (module + slot reference, display functions read the slot's active delay mode live on each query; underlying param value always normalised 0–1): Free-running displays numeric 1–2000 ms as integer milliseconds below 1 s (`375 ms`) and seconds to 2 decimals at or above (`1.50 s`), typed entries in milliseconds; Synced displays numeric step index 0–12 as the snap label plus `beat` for exactly 1 beat and `beats` otherwise (`1/16 beats`, `1 beat`, `4 beats`), typed entries as step indices. Master Crossfader quantity reads the master crossfader mode live: Dry/Wet mode displays `100% Dry` at 0, `100% Wet` at 1, `50% Dry/Wet` at centre, otherwise `<n>% Wet` above centre or `<n>% Dry` below; A/B mode displays `100% FX 1` at 0, `100% FX 2` at 1, `50% FX 1/FX 2` at centre, otherwise the dominant side percentage (`75% FX 2`, `80% FX 1`). Channel crossfader quantity displays `<round(p × 100)>% A-to-B`, except exactly 0.5 displays `50% A-to-B, silence at centre`. DJ Filter quantities (slot and master) display `Flat` at exact centre, otherwise `LPF <freq>` / `HPF <freq>` with frequency as integer Hz below 1000 and kHz to 1 decimal (trailing `.0` trimmed) at or above. Stutter Division, Reverse Length, and synced delay labels append `beat` for exactly 1 beat and `beats` otherwise; Stutter Length displays beats to 2 decimals.

## Input IDs

### Per-Channel Inputs (repeated for channels 1-8)

| Input ID | Name |
|---|---|
| `CH_X_A_IN` | Channel X A Input |
| `CH_X_B_IN` | Channel X B Input |
| `CH_X_CROSSFADE_CV` | Channel X Crossfader CV Input |
| `CH_X_PAN_CV` | Channel X Pan CV Input |
| `CH_X_FILTER_CV` | Channel X Filter Cutoff CV Input |

### Return Inputs (repeated for returns 1-4)

| Input ID | Name |
|---|---|
| `RET_X_LEFT_IN` | Return X Left/Mono Input |
| `RET_X_RIGHT_IN` | Return X Right Input |

### Global and Master Inputs

| Input ID | Name |
|---|---|
| `TEMPO_CLOCK_IN` | Tempo Clock Input |
| `MASTER_DJ_FILTER_CV` | Master DJ Filter CV Input |

### FX Slot CV Inputs (repeated for FX 1 and FX 2)

| Input ID | Name |
|---|---|
| `FX_X_STUTTER_DIV_CV` | FX X Stutter Division CV Input |
| `FX_X_STUTTER_LEN_CV` | FX X Stutter Length CV Input |
| `FX_X_STUTTER_AMT_CV` | FX X Stutter Amount CV Input |
| `FX_X_DELAY_DRYWET_CV` | FX X Delay Dry/Wet CV Input |
| `FX_X_DELAY_FEEDBACK_CV` | FX X Delay Feedback CV Input |
| `FX_X_BITCRUSHER_CV` | FX X Bitcrusher Amount CV Input |

There is no CV for reverse length, the slot DJ filter, delay time, the delay feedback filter, the master crossfader, master level, compressor, warmth, or protection. There are no stutter or reverse gate inputs and no stutter switch or button.

## Output IDs

| Output ID | Name |
|---|---|
| `MASTER_LEFT_OUT` | Master Left Output |
| `MASTER_RIGHT_OUT` | Master Right Output |
| `POLY_REC_OUT` | Polyphonic Recording Out |
| `CH1_DIRECT_OUT` | Channel 1 Direct Output |
| `CH2_DIRECT_OUT` | Channel 2 Direct Output |
| `CH3_DIRECT_OUT` | Channel 3 Direct Output |
| `CH4_DIRECT_OUT` | Channel 4 Direct Output |
| `CH5_DIRECT_OUT` | Channel 5 Direct Output |
| `CH6_DIRECT_OUT` | Channel 6 Direct Output |
| `CH7_DIRECT_OUT` | Channel 7 Direct Output |
| `CH8_DIRECT_OUT` | Channel 8 Direct Output |

Direct output IDs are appended after `POLY_REC_OUT` (append-only rule); their tab position is inside each channel strip (see Channel Processing Order), not in enum order. Total outputs: 11.

## Light IDs

| Light ID | Name | Behaviour |
|---|---|---|
| `MASTER_CLIP` | Master Clip Light | Audio mode: lights when either final master output reaches at least 9.5 V absolute (after protection; with Protection Off the output can pass 10 V and the light stays on at or above 9.5 V). Disabled in CV mode, where no ceiling applies. Supplementary visual feedback only; no information is visual-only. |

## Signal Mode (Audio / CV)

Signal Mode is a global per-instance context-menu state, saved in patch JSON and mixer config files. Default is **Audio**, which applies all DSP exactly as specified below.

**CV mode** is for using one whole Crossfire instance to mix CV signals. Audio and CV mixing are not combined within one instance; use separate instances in the same patch.

In CV mode the following audio-shaping stages are bypassed automatically. Their parameters, stored settings, and CV inputs remain present and saved, but have no effect while CV mode is active:

- Per-channel filters (stored type, resonance, cutoff knob, and filter cutoff CV are inactive)
- Master compressor
- Master warmth
- Master DJ filter and its CV
- Master output protection, so no 10 V ceiling applies in CV mode
- Master Clip Light is disabled in CV mode

The following remain active in both modes: channel crossfade and curves, gain, mute, solo and their smoothing, phase invert, pan and pan laws, returns, master level and mute, the master crossfader, and the FX slots. Selecting an FX effect remains an intentional creative choice in CV mode, so effects apply their algorithms to CV signals unchanged, including the slot DJ filter high-pass side and the delay feedback filter.

There is no protection ceiling or automatic limiting in CV mode. Summed CV can exceed ±10 V, and gains apply to CV exactly as they do to audio. Switching Signal Mode clears channel-filter, master DJ filter, and compressor transient state only (slot DJ filters remain active in CV mode and are never cleared by a mode switch; warmth is stateless), so legacy audio state cannot burst into CV output when returning to Audio mode.

## Tempo Source

- One shared **Tempo Clock Input** for the whole module, with a **Tempo Clock Division** selector knob (snap positions Quarter, 8ths, 8th triplet, 16ths, 16th triplet, 32nds, 32nd triplet, 64ths pulses per beat, default 16ths) placed immediately after it in tab order.
- Default tempo is the global Rack BPM. As-built note (2026-12-09): the Rack SDK version this project builds against exposes no public transport-BPM call (verified in the SDK headers during implementation), so the global fallback currently resolves to the locked 120 BPM guard value whenever no valid derived tempo clock is active. Surfacing the real transport BPM is a one-line change if a future SDK exposes it; the derived-clock path is unaffected.
- If clock pulses are patched in, derived BPM is `60 / (pulse interval seconds × selected pulses per beat)`, clamped to 30–300. With the default 16ths setting, ordinary sequencer sixteenth-note clocks read correctly with no selection needed; choose Quarter only for quarter-note clock sources.
- Tempo state machine (locked, suite rule): standard Schmitt-trigger rising edges on channel 1 only. The first edge records time only. Each later edge measures the interval; the held derived BPM is clamped 30–300 with no averaging, and remains valid while the age since the last edge is at most twice the last measured interval, after which global Rack BPM applies. An interval longer than twice the previous interval is discarded as a gap (edge re-records time only; the following edge re-measures). No glitch/median filter in v1: one spurious pulse moves tempo for one interval (clamped at 300) and the next honest interval restores it.
- Changing Tempo Clock Division recomputes the held BPM immediately from the last interval with the new pulses per beat if still valid, otherwise the next edge sets it. Unpatching clears derived state immediately.
- Delivery: the effective BPM (valid derived, otherwise global) is clamped 30–300 from either source, with a zero or non-finite global BPM treated as 120, and pushed once per process block. Native synced delay retaps continuously per sample; Stutter/Reverse apply new BPM at their own next capture/cycle boundary inside the port, never restarting a cycle in progress.
- Used by stutter division and length, clock-synced delay time, and reverse length. Free-running delay time is unaffected.

## DSP Behaviour

### Channel Processing Order

Unified smoothing policy (locked): every continuous audio-affecting position — channel and master crossfader effective positions (knob plus CV), pan effective positions, filter and DJ-filter cutoffs (log domain), slot Mix values, and all gains — is smoothed per sample with coefficient `clamp(sampleTime × 50, 0, 1)` toward its target, initialised to the target at construction, load, import, and reset. Centre snap (locked): effective targets for channel crossfaders, pans, and slot/master DJ filters snap to exact centre within ±0.01 before smoothing and display (underlying param values unchanged; custom quantities display the snapped centre strings within the epsilon), so silence at centre, pan centre, and DJ Flat are reachable by 7-bit MIDI as well as keyboard. Discrete switches apply immediately, except mute/solo which act through the smoothed gain. All inputs are mono in v1: a polyphonic cable contributes channel 1 only and other channels are ignored (the Tempo Clock Input likewise uses channel 1 only).

For each channel, in this order:

1. Read mono A and B inputs (channel 1 only if polyphonic), sanitized. Unpatched inputs are silent.
2. Apply the global crossfade curve (see below) at the smoothed crossfader position. Exactly one source is audible at a time. Centre is silence. The active source fades in from silence at centre to full volume at its extreme.
3. Apply channel gain and phase invert to the mono signal. Gain, mute, and solo gating share one FD16-style smoothed gain state, so gain changes and mute/solo transitions are click-safe with roughly 20 ms smoothing. A channel is active only when it is not muted and, if any channel's Solo switch is On, it is soloed (solo-in-place, FD16 semantics exactly: any Solo switch counts as solo-active even if that channel is muted, so a muted-plus-soloed channel silences every channel including itself). Target linear gain is `levelDb ≤ −90 ? 0 : 10^(levelDb/20)` when active, else 0; state advances `state += (target − state) × clamp(sampleTime × 50, 0, 1)` and initialises to its target at construction, load, import, and reset.
4. Apply the mono channel filter: state-variable biquad filter (RBJ low/high-pass/band-pass coefficients, implemented after the shared-port sweep replaced garbled TPT integrator equations; same cutoff/Q mappings), type from the channel's stored selected-channel settings, exponential 20 Hz to 20 kHz cutoff, Q 0.7 to 10. The band-pass tap is divided by Q (unity peak gain at centre frequency). Cutoff is smoothed in the log domain per sample with coefficient `clamp(sampleTime × 50, 0, 1)`. Bypassed in CV mode.
5. Pan the filtered mono signal to stereo using the global pan law at the smoothed pan position (knob plus Pan CV, smoothed and centre-snapped per the unified policy above).
6. Tap the channel direct output: mono fold-down `(L + R) × 0.5` of the panned stereo signal from step 5, sanitized. The tap is always on and does not affect the master sum, FX slots, or recording modes. Muted/solo-excluded channels output silence here (their smoothed gain target is 0). In CV mode the same fold-down applies with the filter bypassed and pan/gain still active.
7. Sum the stereo channel signal into the master bus.

### Crossfade Curves (global, context menu, default Linear)

Let `d` be the normalized distance from centre: 0 at centre, 1 at the active source's extreme.

- **Linear:** active source gain = `d`
- **Logarithmic:** active source gain = `sqrt(d)`
- **Cut:** active source gain rises smoothly from 0 at centre to 1 at `d = 0.25`, then stays at 1 to the extreme. Formula: with `t = clamp(d / 0.25, 0, 1)`, gain is `t × t × (3 − 2t)` inside the inner quarter and 1 beyond it.

The inactive source gain is always 0. Curves never blend both sources and never exceed full volume for the active source.

### Pan Laws (global, context menu, default Linear)

Pan position `p` runs from -1 (full left) to 1 (full right). Gains apply to the mono channel signal.

- **Linear:** `p < 0`: L = 1, R = 1 + p. `p >= 0`: L = 1 - p, R = 1. Centre is full volume on both sides.
- **-3 dB (equal-power):** theta = (p + 1) × π/4. L = cos(theta), R = sin(theta). Centre is -3 dB on both sides, constant total power.
- **-6 dB:** L = cos²(theta), R = sin²(theta). Centre is -6 dB (0.5) on both sides, constant amplitude sum.

All laws give full volume on the chosen side and silence on the other at the extremes.

### Returns

- Stereo returns sum directly into the master bus before the FX slots, with no pan, filter, phase invert, or solo.
- If only one input of a stereo return is patched, that signal is duplicated to both sides, so a mono source in either input plays centred. If neither is patched, the return is silent.
- Return level and mute share one FD16-style smoothed gain state, applied equally to left and right.

### Master Chain Order

1. Sum all channel outputs and return outputs into the master bus.
2. FX Slot 1 in series, then FX Slot 2 in series. Each slot blends its dry input with its wet effect output by its Mix knob.
3. Master crossfader selects the signal fed to the master processing:
   - Dry/Wet mode: dry tap is the master sum before the FX slots, wet tap is the signal after FX Slot 2.
   - A/B mode: A tap is the signal after FX Slot 1, B tap is the signal after FX Slot 2.
   - Equal-power blend (cos/sin) at the smoothed blend position. Centre has both sides audible with no loudness dip. Default mode Dry/Wet, knob at full wet. Switching mode changes tap sources immediately with the smoothed position state retained and no crossfade between modes (seamless at full wet, where both modes read the after-FX2 signal; an audible tap change at centre is accepted as a deliberate mode change).
4. Master compressor: FD16 ButterComp2 adaptation copied verbatim by function (`processMasterCompressor`, `/Users/studiomac/Documents/open code projects/fd16/src/Fd16.cpp:250`, state reset by `resetCompressorState()` at line 634), percentage knob, default 0% off, called with VCV levels scaled by 0.2 into the processor and back by 5 (FD16 lines 768–772). One-knob mapping transcribed exactly: `inputgain = 10^((amount × 14)/20)`, `compfactor = 0.012 × (amount/135)`, `outputgain = ((inputgain − 1)/1.5) + 1`; bypassed at amount ≤ 0.0001 and in CV mode. The Airwindows ButterComp2 MIT attribution comment is retained in the copied code.
5. Master warmth: FD16 `applyWarmth` copied verbatim (`Fd16.cpp:671-680`), called with ÷5 / ×5 scaling. Bypassed at drive ≤ 0.0001 and in CV mode; otherwise drive gain = 1 + drive × 4, `y = tanh(x × gain)`, makeup gain `1 / tanh(gain × 0.5)`, output `y × makeup × 0.5`. Default 0% off.
6. Master DJ filter: stereo linked state-variable biquad filters (RBJ morph, as built), same mapping as the slot DJ filter, with its own CV. Bypassed in CV mode.
7. Master level and mute: one FD16-style smoothed gain state combining level and mute. Target linear gain is `levelDb ≤ −90 ? 0 : 10^(levelDb/20)`, multiplied by 0 when muted; state advances `state += (target − state) × clamp(sampleTime × 50, 0, 1)` and initialises to its target at construction, load, import, and reset.
8. Master output protection: `10 × tanh(signal / 10)` per side, default On, applied last in Audio mode. Bypassed in CV mode, where no ceiling applies.
9. Outputs. Sanitize all outputs.

### DJ Filter Mapping (slot and master)

One stereo-linked state-variable biquad filter pair (RBJ low/high-pass morph, as built), fixed Q 0.707, no resonance peak.

- Centre (0): flat/bypassed. The filter always processes the signal so its state stays current; only the output is dry at exact centre, otherwise filtered. There is no dead zone: epsilon off centre is a 20 kHz low-pass (left) or 20 Hz high-pass (right).
- Left (negative): low-pass. Cutoff sweeps exponentially from 20 kHz at centre to 20 Hz at full left.
- Right (positive): high-pass. Cutoff sweeps exponentially from 20 Hz at centre to 20 kHz at full right.
- Cutoff is smoothed in the log domain per sample with coefficient `clamp(sampleTime × 50, 0, 1)` toward its target, so centre crossings and knob moves do not zipper. Mode (low-pass/high-pass) follows the sign of the smoothed position; there is no centre-snap tolerance beyond exact centre bypass.

### Master Effects

All effects run continuously when their slot type is selected. No gate, trigger, switch, or button is required for any effect. A slot with Type Off passes its input unchanged as its wet output regardless of Mix (Mix is inert while Off). Each slot's Mix value is smoothed per sample with coefficient `clamp(sampleTime × 50, 0, 1)` toward its target (knob plus CV), initialised to the target at construction, patch load, and Reset. Effect outputs are sanitized.

Implementation route (locked hybrid, decided 2026-12-09): Stutter and Reverse below are implemented by the vendored shared Electribe FX Rack Port v2 (`/Users/studiomac/Documents/open code projects/Electribe FX Rack Port/`, pinned snapshot with `kFxRackPortVersion = 3` recorded), identified by port ID strings `stutter` (`FX_Stutter`, zero-based port type 16) and `reverse` (`FX_Reverse`, zero-based port type 17) — not “types 17 and 18”. Port behaviours adopted explicitly: Stutter outputs dry before its first capture completes; Reverse uses separate ring and snapshot buffers, Hann-windowed grains in Granular mode, and its per-processor seeded shuffle as implemented in the vendored code. Conversions from Crossfire real values to port normalised edits: Stutter Division step index (0–3) divided by 3, Length by the inverse exponential mapping (position = log(length/0.25) / log(16)), Amount as a plain 0–1 fraction; Reverse Length step index (0–8) divided by 8, Mode below 0.5 = Buffer-based and at or above 0.5 = Granular; Edit 3 is passed at 0.5 for Reverse. Interface contract: type changes detected during `process()` set a pending-prepare flag and `prepare` runs on the UI thread under the data lock (never on the audio thread), as in Sample Jockey; `setTempo(effectiveBpm)` is pushed once per process block; `retrigger()` is never called (Crossfire has no triggers). The port's internal ×0.2 in / ×5 out level scaling is net unity for Stutter and Reverse, preserving CV-mode “applied unchanged” behaviour. Delay, Bitcrusher, and DJ Filter are native Crossfire implementations per the specifications below, which remain authoritative; no port types are reused for them (port delays, Decimator, and Low/High Pass filters do not match Crossfire's locked ranges, law, or centre bypass).

**Stutter (continuous beat-repeat):**

- Captures a stereo slice of Division beats, repeats it for Length beats, then captures a new slice. Amount blends the repeating slice against the dry signal: 0% is inaudible, 100% fully replaces dry while repeating. Stereo slices repeat per side.
- Division: 1/4, 1/8, 1/16, 1/32 beat, default 1/16.
- Length: 0.25 to 4 beats exponential, default 1 beat.
- Amount: 0% to 100%, default 100%.
- CV on division, length, and amount. Snapped targets (division) round to the nearest step after CV modulation.

**Delay:**

- Stereo independent delay lines, no ping-pong, allocated for 8 seconds per side (4 beats at the 30 BPM effective floor) at construction/sample-rate change on the UI thread. Taps use linear interpolation. Synced time retaps continuously per sample from the current effective BPM; free-running time converts directly to samples. Time/BPM changes move the read position immediately with no ramp (slot Mix smoothing covers output click safety). No limiter is added.
- Free-running time: 1 ms to 2 s exponential, default 375 ms.
- Clock-synced time: snap beat values (see parameter table), default 1 beat, converted using the shared tempo source.
- Free-running and synced times are stored separately per slot. Switching the per-slot delay mode loads the stored time for the new mode.
- Feedback: 0% to 95%, default 30%, with CV. Per side, the delayed output feeds a one-pole low-pass with coefficient `1 − exp(−2πfc/sampleRate)`, multiplied by the feedback amount and added to the input written into the line; the wet tap is the unfiltered delayed signal.
- Feedback filter: high-cut in the feedback path only, 100 Hz to 20 kHz, default 20 kHz (near-open at lower sample rates), no CV.
- Delay Dry/Wet CV modulates the slot Mix knob. No separate dry/wet base knob.

**Bitcrusher:**

- One Amount percentage, default 25%, with CV.
- 0%: pristine, 16-bit, full sample rate.
- Increasing amount reduces bit depth from 16 to 1 bit (`bits = round(16 − 15 × amount)`, clamped 1–16) and increases the sample-and-hold divisor through powers of two only (`divisor = 2^round(amount × 5)`: 1, 2, 4, 8, 16, 32, with thresholds at amount 0.1, 0.3, 0.5, 0.7, 0.9). Quantisation (locked formula, full-scale reference 10 V): `y = clamp(x/10, −1, 1)`, `levels = 2^(bits−1)`, output `round(y × levels)/levels × 10` volts (16 bits effectively pristine; 1 bit is the three-level limit of the same formula). Zero-order hold is per side with independent float phase counters: increment per sample, requantise held output when phase reaches the divisor.

**Reverse:**

- Continuous. Captures the last Length beats of stereo audio and plays them reversed in a loop, recapturing each cycle.
- Buffer-based (default): straight reversed loop.
- Granular: small reversed grains from the captured window played in a shuffled order, reshuffled each window, using a per-instance seeded random state.
- Length snap beats: 1/16, 1/8, 1/4, 3/8, 1/2, 3/4, 1, 2, 4 beats, default 1 beat. No CV.

**DJ Filter (slot):**

- Uses the DJ Filter Mapping above, stereo within the slot's wet path. Slot Mix controls dry/wet. No CV.

### CV System

Every CV input has an on-panel mode switch and amount knob. CV is treated as bipolar centred on 0 V, with ±10 V as full scale.

- Let `s = clamp(cv / 10, -1, 1)` and `depth` be the amount knob value (0 to 1, displayed as a percentage).
- **Off:** CV ignored.
- **Attenuator:** only positive CV modulates, `delta = max(s, 0) × depth`.
- **Attenuverter:** bipolar CV modulates, `delta = s × depth`.
- `delta` is added to the target's normalized control position and clamped to the target range:
  - Crossfader, unipolar effect percentages, delay feedback, mixes: position 0 to 1.
  - Pan and master/slot DJ filter: position -1 to 1.
  - Filter cutoff and delay feedback filter positions are normalized log-frequency positions (0 = minimum Hz, 1 = maximum Hz).
  - Stutter length position is a normalized log-beats position (0 = 0.25 beats, 1 = 4 beats).
  - Snapped targets (stutter division, synced delay time is not CV-controlled) round to the nearest step after modulation.
- Defaults everywhere: mode Off, amount 100%.
- In CV mode, modulation CV remains active for crossfader, pan, and FX targets. Filter cutoff CV and master DJ filter CV are inactive because those stages are bypassed.

### Selected Channel Storage

- Filter type, resonance Q, and phase invert are stored in per-channel arrays of 8, initialised at construction to low-pass, Q 2.7, phase invert Off for every channel. The three detail parameters always reflect the selected channel.
- Synchronisation (locked tracker algorithm, in `process()` before DSP under the data lock): trackers are last-selected channel (initially unset) and last values for type (int), resonance (float), and phase invert (int). If the clamped selector differs from the tracker, the module's selected channel is set first, that channel's stored values are loaded into the detail params, trackers are set to the loaded values, and sync returns without write-back. If unchanged, each detail param is compared with its tracker (non-finite sanitised to the tracker) and differences are stored into the selected channel's arrays. DSP always reads the stored arrays for all channels, never the detail params directly.
- Trackers reset to unset at construction, after `dataFromJson`/config import (stored arrays are authority; detail params overwritten from the restored selected channel), and on module reset — otherwise a patch loaded with Channel 5 selected would write Channel 5's detail values into Channel 1's stored array on the first sample. Loads, resets, and imports clamp stored values and refresh the detail parameters from the selected channel.
- Paste channel settings to selected writes both the selected channel's dedicated params (crossfader, gain, mute, solo, pan, cutoff, CV pairs) via `setValue` and its stored detail arrays, the detail params, and the trackers, so the next sync cannot overwrite the paste with stale detail values. Copy selected channel to all first forces a sync write-back under the lock, then reads the stored arrays.
- Delay-mode sync (same tracker pattern per FX slot): per slot state is active delay mode, stored free-running time, stored synced step, last-mode tracker, and last Delay-Time-param tracker. The context-menu mode switch is the sole mode-change actor: it writes the current param position into the old mode's store, flips the flag, sets the Delay Time param to the new mode's stored value, and updates the trackers. `process()` write-back stores param changes into the active mode's store only. On every load path (patch, config import, master-effects preset) the two stored times per slot are the authority: the Delay Time param is overwritten from the active mode's store and trackers reset. Construction defaults are stored free-running 375 ms and stored synced 1 beat per slot, active mode synced, with the Delay Time param initialised to the synced 1-beat position. Master-effects preset scope includes both stored delay times per slot.

### Polyphonic Recording Output

One polyphonic output. Mode is a context-menu check list, default **Master only**. Voice layout is sequential per mode with no gaps. All tap signals are sanitized. Mono fold-downs use (L + R) × 0.5.

1. **Off:** 0 voices.
2. **Master only:** Master L, Master R — the final outputs, identical to the separate master outputs; protected in Audio mode and unprotected in CV mode. 2 voices.
3. **Stems only:** Channels 1-8 mono stems after crossfade, smoothed gain/mute/solo, phase invert, and filter, before pan; the filter step is bypassed in CV mode. 8 voices.
4. **Returns only:** Returns 1-4 mono fold-downs after smoothed level/mute. 4 voices.
5. **Master, stems, and returns:** Master L/R, channel stems, return stems. 14 voices.
6. **Master, stems, returns, and effects:** Mode 5 plus the wet mono fold-down after FX Slot 2 (before the master crossfader) and the master crossfader blend mono fold-down (after the master crossfader, before the compressor). 16 voices.

## Context Menu State (not parameters)

| State | Values | Default |
|---|---|---|
| Signal Mode (whole instance) | Audio / CV | Audio |
| Crossfade curve (global) | Linear / Logarithmic / Cut | Linear |
| Pan law (global) | Linear / -3 dB / -6 dB | Linear |
| Polyphonic recording mode | Six modes above | Master only |
| Master crossfader mode | Dry/Wet / A/B | Dry/Wet |
| FX 1 Delay Mode | Clock-synced / Free-running | Clock-synced |
| FX 2 Delay Mode | Clock-synced / Free-running | Clock-synced |
| FX 1 Reverse Type | Buffer-based / Granular | Buffer-based |
| FX 2 Reverse Type | Buffer-based / Granular | Buffer-based |

## Context Menu Actions

Channel operations use Selected Channel. There are no per-channel sends and no sends copy/paste.

- Copy selected channel settings
- Paste channel settings to selected channel
- Copy selected channel to all channels
- Reset selected channel to defaults
- Reset all channels to defaults
- Copy master effects settings
- Paste master effects settings
- Reset master effects to defaults
- Save master effects preset... (file dialog)
- Load master effects preset... (file dialog)
- Crossfade curve check list
- Pan law check list
- Signal Mode check list (Audio / CV)
- Polyphonic recording out check list
- Master crossfader mode check list
- FX 1 Delay Mode check list
- FX 2 Delay Mode check list
- FX 1 Reverse Type check list
- FX 2 Reverse Type check list
- Export mixer config (JSON)... (file dialog)
- Import mixer config (JSON)... (file dialog)
- Reset mixer config

Undo (locked): paste channel settings, paste master effects settings, copy selected channel to all channels, reset selected channel, reset all channels, reset master effects, reset mixer config, mixer config import, and master effects preset load are each wrapped in a single `history::ModuleChange` undo action created before the change, restoring parameters and custom state together. Continuous synchronisation (selected-channel detail loads, Delay Time overwrites on mode switch, tracker write-backs) uses direct `setValue` with no history actions. Copy actions change nothing and create no history.

Clipboard scope:

- Channel clipboard: every per-channel setting for one channel (crossfade, gain, mute, solo, pan, filter cutoff, stored filter type/resonance/phase invert, and all three channel CV mode/amount pairs). Session-only, not saved in patch JSON. Pasting with an empty clipboard does nothing.
- Master effects clipboard: both slots completely (type, mix, every dedicated effect parameter for all types, every effect CV mode/amount pair, per-slot delay modes, per-slot reverse types). Session-only.
- Both clipboards are cleared on Reset mixer config and on Import mixer config.

File formats (locked schemas, decided 2026-12-09):

- Mixer config export/import: wrapper root object with `plugin`: `"Crossfire"`, `module`: `"Crossfire"`, `formatVersion`: `1`, a `params` object, and a `data` object. `params` contains all 164 parameters keyed by decimal ParamId index as strings (`"0"` to `"163"`, stable under the append-only ParamId rule) with float values; export iterates the ParamId enum generically. `data` contains exactly the patch-JSON custom-state schema below. Default dialog filename `crossfire-mixer-config.json`.
- Master effects preset files: same identification and `formatVersion`: 1, plus `kind`: `"masterEffectsPreset"`, a `params` object restricted to the FX slot parameters (same decimal keys), and a `data` object restricted to `delayMode`, `reverseType`, `storedDelayFreeMs`, and `storedDelaySyncedStep` for both slots — both stored delay times included. Default dialog filename `crossfire-master-effects-preset.json`. A preset file cannot be loaded as a mixer config or vice versa: `kind` must match the action.
- Validation (strict, deliberately diverging from FD16 code behaviour): the root must be an object with the exact identification strings above and `formatVersion` exactly integer 1 (higher versions rejected in v1); mixer config requires `params` and `data` objects and no `kind`; preset requires `kind` exactly `"masterEffectsPreset"`. A raw unwrapped object is rejected. Any validation failure leaves the module completely unchanged. Unknown fields are ignored. Mixer-config and preset imports keep current values for missing fields (distinct from patch-load default fallback), clamp every value to range, then perform the same refresh as patch load (selected-channel detail params, Delay Time params from active stores, sync trackers reset, DSP transient state and both clipboards cleared). Preset loads clear only the FX slots' transient state.
- Rack's built-in Preset menu is supported in v1: it captures parameters plus `dataToJson()` custom state automatically and coexists with these custom files. Session clipboards are not part of built-in presets. The `formatVersion` starts at 1 for Crossfire; no legacy FD16 version reinterpretation applies.

## JSON Save/Load (patch)

Rack saves all parameter values automatically. Custom state saved by the module:

- Per-channel stored filter type, resonance Q, and phase invert arrays
- Signal Mode
- Crossfade curve
- Pan law
- Polyphonic recording mode
- Master crossfader mode
- Per-slot delay modes
- Per-slot reverse types
- Per-slot stored delay times (free-running milliseconds and synced beat step, separately)

Patch JSON keys and encodings (locked): `signalMode` int (0 Audio / 1 CV), `curve` int (0 Linear / 1 Logarithmic / 2 Cut), `panLaw` int (0 Linear / 1 −3 dB / 2 −6 dB), `recordingMode` int 0–5 in the documented mode order, `masterXfaderMode` int (0 Dry/Wet / 1 A/B), `filterType` array of 8 ints (0 Low-pass / 1 High-pass / 2 Band-pass), `filterQ` array of 8 floats (raw resonance knob positions), `phaseInvert` array of 8 ints (0/1), `delayMode` array of 2 ints (0 Clock-synced / 1 Free-running), `reverseType` array of 2 ints (0 Buffer-based / 1 Granular), `storedDelayFreeMs` array of 2 floats, `storedDelaySyncedStep` array of 2 ints (step index 0–12 into the documented 13-value snap table). Missing or invalid fields fall back to defaults field by field.

On load: clamp all values, refresh selected-channel detail parameters and Delay Time params from the stored arrays (stored arrays are authority), reset all sync trackers, initialize smoothed gains to their current targets (never to 1.0 — FD16's reset sets smoothed gains to 1.0 at `Fd16.cpp:661-663`, which must not be copied here because Crossfire channel mutes default On with target 0), clear DSP transient state (filters, delay lines, stutter/reverse buffers, compressor state), and clear both clipboards. On reset: restore every parameter and custom state to the defaults in this specification.

## Defaults Summary

- Gains: channel, returns, master all 0 dB (range -90 to +90 dB, -inf at minimum).
- Channel mutes On, solos Off. Return mutes On. Master mute Off. Protection On.
- Crossfaders centre (50%, silence). Pans centre.
- Channel filters per channel: low-pass, 20 kHz, Q 2.7, phase invert Off. Selected Channel 1.
- Compressor 0%, warmth 0%, master DJ filter Flat, master crossfader Dry/Wet mode at full wet.
- FX slots: type Off, mix 50%, effect parameters at their table defaults, all effect CV modes Off at 100%.
- Every CV mode Off, every CV amount 100%.
- Context: Signal Mode Audio, Linear curve, Linear pan law, Master-only recording, Dry/Wet master crossfader, synced delay per slot, buffer-based reverse per slot.

## Accessibility (RackAccess)

- Standard Rack widgets, params, ports, and menus only. No custom widgets, no mouse-only interactions, no hidden gestures.
- Explicit 1-based names throughout: Channel 1-8, Return 1-4, FX 1-2. No FX 0 user-facing names and no abbreviations such as Vol or S1.
- Real-unit readouts for every parameter with a meaningful unit (dB, %, Hz, Q, beats, ms/s, Center/% left/right for pan).
- Tab order follows FD16 group sequence, adapted for Crossfire. See `Accessibility_Notes.md` for the exact group and internal order.
- Signal Mode is a named context-menu check list for the whole instance. In CV mode, bypassed-stage parameters remain tabbable and saved but inactive, and the clip light is disabled.
- All parameters are standard Rack params: MIDI-mappable via MIDI-Map and ConFlyp-compatible.
- No visual-only information. The clip light is supplementary only.

## Not Included (Out of Scope)

- Simultaneous audio and CV mixing within one instance (use separate Audio and CV instances in the same patch)
- Per-channel sends or send buses (direct outputs are always-on post-pan mono taps, not sends)
- Per-channel EQ beyond the channel filter, per-channel pan law, sidechain inputs
- Ping-pong delay
- Stutter/reverse gates, switches, or trigger modes
- CV for reverse length, slot DJ filter, delay time, delay feedback filter, master crossfader, master level, compressor, warmth, or protection

## Amendment — Channel Groups (2026-12-14, design only, not queued)

See `Crossfire_Channel_Groups_Amendment.md`: 4 groups (Level dB /
Mute / Solo, 12 appended params), main-menu assignment covering
channels 1–16, post-fader semantics with combined channel+group
solo-in-place, expander message extension, panel widened with a
groups column. Written and ready for the build queue by owner
instruction, but **not queued and not authorised for build yet**.

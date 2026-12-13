# Crossfire - Project Goals and Constraints

## Goals

1. **RackAccess compatibility is first and foremost.** Every design decision must work with VoiceOver and standard Rack keyboard navigation.
2. **Accessibility, stability, reliability, and cross-machine compatibility** are required for every feature.
3. **Do not make changes that reduce accessibility, stability, or cross-machine compatibility.**
4. **Standard VCV widgets, params, ports, menus only.** No custom widgets, no hidden gestures, no mouse-only interactions.
5. **Give params, ports, and menu items clear, specific names.** Explicit and 1-based throughout, following FD16 naming rules.
6. **Group related controls sensibly.** Keep functional groups contiguous in both panel layout and RackAccess tab order, following the FD16 group sequence adapted for Crossfire.
7. **Real-unit readouts.** Every parameter with a meaningful unit displays real values (dB, %, Hz, Q, beats, ms/s, Centre/percent pan). Normalized values are internal only.
8. **Each module is a separate VCV plugin/module package.** Crossfire is its own package (Warrior Audio Labs, Crossfire).
9. **Test builds: no build number in filename.** Do not package or install without user permission.
10. **No build is in progress until the user requests it.** This documentation set is the locked design reference for a future build.

## Constraints

- **No mouse-only or hidden-gesture-only interactions** for important actions.
- **No custom widgets.** Use CKSS, CKSSThree, RoundBlackKnob, RoundBlackSnapKnob, RoundSmallBlackKnob, and PJ301MPort.
- **All params must be MIDI-mappable** via standard Rack MIDI-Map and ConFlyp-compatible.
- **JSON save/load** for all persistent settings, patch JSON plus versioned config export/import following FD16 conventions.
- **Reset behavior** must restore locked defaults consistently, including context-menu state and stored per-channel values.
- **No audio-thread allocations.** Native buffers are allocated at construction and on sample-rate change only; vendored-port processor buffers are allocated by UI-thread `prepare` drains (pending-prepare flags set during `process()`), never on the audio thread.
- **Click-safe transitions.** Gain, mute, solo, return, and master level changes use FD16-style smoothing.
- **One signal type per instance.** Each instance is in Audio or CV Signal Mode (context menu, default Audio). Simultaneous audio and CV mixing within one instance is out of scope; separate instances in the same patch serve separate mixing jobs. CV mode bypasses audio-shaping stages and has no protection ceiling.
- **Focused selection pattern only where locked.** Selected Channel edits per-channel filter type, resonance, and phase invert. All other per-channel controls are dedicated per channel. All FX effect parameters are dedicated per slot and always on the panel.
- **Mutes default to On** for channels and returns, per project convention. Master mute defaults Off. Protection defaults On.
- **Panel accessibility over panel size.** Standard control sizes and spacing are non-negotiable. The ultra-wide panel grows if necessary rather than shrinking or hiding controls.

## Architecture Summary

- 8 channels, each a mono A/B crossfader with centre silence, then gain, phase invert, mono filter, pan, and smoothed mute/solo gating into the master sum.
- 4 stereo returns with level and mute summing directly into the master.
- 2 serial master FX slots (Stutter, Reverse, Delay, DJ Filter, Bitcrusher), each with dedicated parameters for every effect type.
- Master crossfader (Dry/Wet or A/B) after the FX slots, then FD16 compressor, warmth, DJ filter, smoothed level/mute, and protection last.
- One shared Tempo Clock Input with a Tempo Clock Division selector (default 16ths) overriding global Rack BPM for beat-based features.
- Polyphonic recording output with six locked modes.
- Per-instance Audio/CV Signal Mode: CV mode bypasses channel filters, compressor, warmth, master DJ filter, and protection, and disables the clip light, while mixing/scaling controls and user-selected FX remain active.

## What Crossfire Is Not

- Not a traditional DJ tune-mixer (song-to-song crossfading with EQ per channel)
- Not a replacement for FD16: FD16 is a 16-channel stereo mixer with sends/returns and stereo direct outputs. Crossfire is an 8-channel mono-source crossfader mixer with master FX slots, recording stems, no sends, and per-channel post-pan mono direct outputs.
- Not a stereo-input channel mixer: channel A and B inputs are mono. Pan creates the stereo image.
- Not a simultaneous audio-plus-CV mixer within one instance: downstream stages cannot process summed audio and CV differently. Use separate Audio and CV instances.
- Not a module with hidden or renamed controls: every effect parameter for every type is always present with a stable name.

## Alignment with FD16

Crossfire deliberately reuses proven FD16 machinery and conventions:

- Contiguous channel strips, then returns, then master/utility, then outputs, in panel layout, code order, and tab order
- Explicit 1-based naming with no abbreviations
- GainDb -90 to +90 dB quantities with -inf at minimum
- Pan display as Center or percent left/right
- One-knob ButterComp2 compressor adaptation and tanh warmth, with FD16 level scaling
- Tanh output protection, applied after master level
- Click-safe smoothed gain/mute/solo transitions
- Selected Channel selector for copy/paste and detail editing
- Versioned JSON export/import with format identification, clamping, and tolerance of missing or unknown fields
- Polyphonic recording output modes following the FD16 pattern, extended for Crossfire taps

## Alignment with Tropic Step / Tropic Raine

Crossfire follows the same accessible editing paradigm established in Tropic Step and Tropic Raine where it applies:

- Essential controls on-panel for direct access
- Clear param names for VoiceOver
- Contiguous tab groups
- Standard VCV widgets only
- Selected-item detail editing (Selected Channel) with stored per-item values loaded into detail parameters

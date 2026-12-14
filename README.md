# Crossfire

This is Crossfire, a DJ style mixer plugin for VCV Rack. You connect sound sources to the crossfaders, and use the crossfaders to flick between the two sound sources you have connected to them. The mixer also has a FX and a master section. It is 100% compatible with the Rack Access accessibility solution and should be fully compatible and usable to those blind users using screen readers. I became inspired to make this after making sample jockey. I was inspired to make this DJ mixer, after becoming inspired by the ways that DJs. interact with their musical ideas. This mixer also has an expander, which adds more channels. To use the expander, just make sure that it is the next module in line to crossfire in your rack. Both Crossfire and its expander were vibe coded with AI, Opencode specifically. I am not a software developer and I do not claim to be. If you are a user, then feel free to enjoy this plugin and report any bugs or errors that you find. And if you are a developer and feel that you can make a meaningful improvement or contribution to this plugin, then please feel free to submit your contributions for review.

An accessible DJ-style crossfader mixer for VCV Rack 2, built with RackAccess
compatibility first, plus its Crossfire Expander (channels 9–16, placed
immediately right of the main module). Every channel is a two-input mono
crossfader — plug one chain into input A and another into input B, then
crossfade between them. Centre is silence: exactly one source is audible at a
time, fading in from silence at centre to full volume at its extreme. This is a
modular mixer for combining oscillators, drum machines, noise sources, and
processed chains whose levels vary wildly — not a traditional DJ tune-mixer.

## Using Crossfire with VoiceOver and RackAccess

Tab order follows FD16-style groups: Channels 1–8 complete, Returns 1–4,
Tempo Clock Input and FX Slots 1–2, then Master and utility, then outputs.
Every parameter speaks real values (dB, %, Hz, Q, beats, ms/s, pan positions).

**Channel strip (×8, plus ×8 more on the Expander):** Channel X A Input and
B Input, **Channel X Crossfader** (CV-controllable; curve — Linear,
Logarithmic, Cut — in the context menu), **Channel X Gain** (−90 to +90 dB,
click-safe smoothed), **Channel X Mute** and **Channel X Solo**,
**Channel X Pan** (CV-controllable; pan law in the context menu), and
**Channel X Filter Cutoff** (20 Hz–20 kHz state-variable biquad,
CV-controllable). Crossfader, pan, and filter cutoff each have a CV input with
an on-panel mode switch (Off / Attenuator / Attenuverter) and amount knob.

**Selected Channel details:** the **Selected Channel** selector loads that
channel’s stored filter type (low-pass, high-pass, band-pass), resonance
(Q 0.7–10), and phase invert into the detail parameters.

**Returns (×4 stereo):** Return X Left/Mono and Right inputs, **Return X
Level** (−90 to +90 dB), and **Return X Mute**. A mono signal in either input
duplicates to both sides; returns sum into the master before the FX slots.

**Master FX slots (×2, serial):** each slot selects Off, Stutter, Reverse,
Delay, DJ Filter, or Bitcrusher, with dedicated knobs per effect type plus a
Mix (dry/wet) knob. Stutter: Division, Length, Amount (CV on all). Reverse:
Length in beats (Buffer or Granular per slot from the context menu). Delay:
free-running or clock-synced per slot, Feedback with feedback high-cut, CV on
feedback and dry/wet. DJ Filter: flat at centre, low-pass down to 20 Hz left,
high-pass up to 20 kHz right. Bitcrusher: one Amount from pristine to 1-bit
with 32× sample-rate reduction. A shared **Tempo Clock Input** with
**Tempo Clock Division** (default 16ths) overrides global Rack BPM for
beat-based features.

**Master section:** signal order is master sum → FX Slot 1 → FX Slot 2 →
master crossfader → compressor → warmth → DJ filter → level/mute →
protection. **Master Crossfader** (Dry/Wet or A/B between the FX slots, from
the context menu), **Master Compressor**, **Master Warmth Drive**,
**Master DJ Filter** (with CV), **Master Level** (−90 to +90 dB),
**Master Mute**, and **Master Output Protection** (tanh limiting, last).

**Signal Mode (context menu, per instance):** Audio (default) or CV. In CV
mode, per-channel filters, compressor, warmth, master DJ filter, and
protection are bypassed automatically while crossfade, gain, mute, solo, pan,
returns, level, and user-selected FX remain active — use one instance for
audio and a separate instance for CV in the same patch.

**Outputs:** Master Left/Right, per-channel **Direct Outputs** (post-pan mono
fold-downs, always on), and a **Polyphonic Recording Output** with six modes
(Off; Master only; Stems only; Returns only; Master+stems+returns; plus FX
wet and crossfader blend mono — up to 16 voices), chosen in the context menu.

## Controls reference (representative)

| Control | Range | Spoken value |
|---|---|---|
| Channel Gain / Return Level / Master Level | −90 to +90 dB | dB |
| Channel Pan / Crossfader | full A–B travel, silence at centre | position/percent |
| Channel Filter Cutoff | 20 Hz–20 kHz | Hz |
| Selected Channel Filter Resonance | Q 0.7–10 | Q |
| FX Mix / amounts | 0–100% | percent |
| Stutter Length / Reverse Length | beats (snapped) | beats |
| Delay Time | 1 ms–2 s / synced beats | ms or beats |
| Master Compressor / Warmth | 0–100% | percent |

Full per-control details are in `docs/Module_Specs.md`.

## Ports

Per channel: A Input, B Input, Crossfader CV, Pan CV, Filter Cutoff CV,
Direct Output. Per return: Left/Mono Input, Right Input. Shared: Tempo Clock
Input; Master Left/Right outputs; Polyphonic Recording Output. The Expander
mirrors channels 9–16 with its own A/B inputs, controls, and direct outputs,
feeding the main module as a linked expander placed immediately to its right.

## Channel groups (new in 2.1.0)

Four channel groups (Group 1–4) in the panel column at the right
end: **Group N Level** (dB), **Group N Mute**, and **Group N Solo**
per group. Assign channels 1–16 (main plus expander) to groups
from the main module’s context menu (“Channel groups”), one group
per channel; unassigned channels are unaffected. Group level
multiplies the post-fader channel gain, group mute silences its
members on top of channel mute, and group solo joins channel solo
in the combined solo-in-place logic across both modules — the
same workflow as FD16’s groups. Assignments persist in patches
and mixer-config files and clear on module reset.

## Building from source

Requirements: [VCV Rack](https://vcvrack.com/) 2.x and the
[Rack SDK](https://vcvrack.com/downloads/) for your platform, plus GNU Make and a
C++11 compiler. This plugin vendors the Electribe FX Rack Port snapshot already
in `src/`; no other dependencies.

```
export RACK_DIR=/path/to/Rack-SDK
make            # build plugin.dylib / plugin.dll / plugin.so
make dist       # create dist/Crossfire-<version>-<os>-<cpu>.vcvplugin
make install    # build and install into your Rack user plugins folder
```

On Windows, build inside MSYS2 (mingw64 shell) with the Windows Rack SDK.
GitHub Actions builds all four packages (macOS x64 and ARM64, Windows x64,
Linux x64) on every push; pushing a tag such as `v1.0.0` publishes them as a
GitHub Release (the tag must match the version in `plugin.json`).

Design notes live in `docs/` (`Module_Specs.md`, `Accessibility_Notes.md`,
`Implementation_Plan.md`).

## Installation

Manual install: unzip the `.vcvplugin` package into Rack’s user plugins folder
(`Documents/Rack2/plugins-mac-arm64/` on macOS ARM64, `plugins-win-x64/` on
Windows, `plugins-lin-x64/` on Linux), then restart Rack. Or use `make install`
when building from source. Place Crossfire Expander immediately right of
Crossfire for channels 9–16.

## Licence and origins

Crossfire is free software under the **GNU General Public License v3.0 or
later** (see the `LICENSE` file). The master compressor, warmth, and
protection stages follow the FD16 conventions from the same suite, and the
 vendored Electribe FX Rack Port v3 snapshot in `src/FxRackPort.hpp/.cpp`
provides the per-sample effect ports (the author’s own Electribe FX project).

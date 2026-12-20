# Blenda for MPC

Blenda's 4-layer workstation as an instrument for Akai MPC standalone hardware, built with the MPC Plugin SDK.
Same engine as the desktop plugin; 500 sounds in 25 categories.

## Install

1. Copy the folder `Blenda - VST - Blenda` into a `VST2 Plugins` folder on a USB drive or SD card used by the MPC.
2. On the MPC: MPC OS **3.10.1 or later**, and Preferences > Enhancements (Beta) > turn on **Enable Enhancements**
   and **External Plugin Support**. Restart if asked.
3. Load it as a plugin program: it is listed under External Plugins. The 500 sounds are in the plugin's preset
   browser (Factory bank, one folder per category), and also in the **Sound** control on the SOUND page.

Blenda is an instrument, so it does not run on the MPC Sample (which loads effects only).

## Pages

| Page | Controls |
|---|---|
| SOUND | Sound, Volume, reverb and delay level; the eight macros (Tone, Attack, Release, Space, Blend, Motion, Character, Width) |
| L1 + L2, L3 + L4 | per layer: on, volume, pan, transpose, cutoff, resonance, attack, release |
| FX | each layer's reverb and delay sends; reverb size, delay time and feedback |
| SEQUENCE | per layer: arpeggiator on, mode, rate, octaves (follows the MPC's tempo and song position) |

Everything else a sound is made of (its engines, sample instruments, oscillators, modulation, the three effects
on each layer) comes with the Sound. Use the desktop Blenda to design sounds in full detail.

## What is different from the desktop plugin

- The **light sample library** (mono, two dynamic layers, fewer notes and shorter tails: 74 MB) instead of the full
  500 MB one, so sounds load fast and fit the MPC's memory. Instruments a sound does not use are released.
- **CPU limits** for the slower MPCs: at most 10 voices and 3 unison voices per layer.
- The desktop plugin's step patterns (16 steps per layer) play as programmed by each sound; the MPC pages expose
  the arpeggiator's on/off, mode, rate and octaves.

## Honest notes

- Built and tested with the SDK's host simulator on a Linux computer. It has **not** been run on an MPC yet.
- CPU: sample-based sounds are light. Dense sounds (four layers of unison synths, granular clouds) may be heavy for
  the 32-bit MPCs (X, Live, Live II, One, Force); the MPC Live III and XL have more headroom.
- Samples: all recordings are CC0 (public domain): see `Content/Library/CREDITS.md`.

Code: AGPL-3.0-or-later (Blenda). The SDK framework is MIT (inMusic).

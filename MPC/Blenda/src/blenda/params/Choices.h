// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#pragma once

namespace blenda::params {

inline constexpr const char* kEngine[]   = { "Analog", "Sample", "Granular", "Pluck", "Mallet", "FM", "Organ", "Choir" };
inline constexpr const char* kWave[]     = { "Saw", "Square", "Pulse", "Triangle", "Sine" };
inline constexpr const char* kSubOct[]   = { "-1 oct", "-2 oct" };
inline constexpr const char* kFilter[]   = { "Off", "LP24", "LP12", "BP12", "HP12", "Notch" };
inline constexpr const char* kLfoShape[] = { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "S&H" };
inline constexpr const char* kLfoDest[]  = { "Off", "Pitch", "Cutoff", "Amp", "Pan", "PW", "Engine 1", "Engine 2" };
inline constexpr const char* kPoly[]     = { "Poly", "Mono", "Legato" };
inline constexpr const char* kFxType[]   = { "Off", "Chorus", "Ensemble", "Phaser", "Flanger", "Drive", "Compressor",
                                             "Delay", "Reverb", "Rotary", "Tremolo", "Auto-Pan", "Bitcrush", "Filter" };
inline constexpr const char* kSync[]     = { "Free", "Sync" };
inline constexpr const char* kDelayDiv[] = { "1/32", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D", "1/2", "1/1" };
inline constexpr const char* kArpMode[]  = { "Up", "Down", "Up-Down", "Down-Up", "Random", "As Played", "Chord" };
inline constexpr const char* kStep[]     = { "Off", "On", "Accent" };
inline constexpr const char* kMidiCh[]   = { "Omni", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16" };

} // namespace blenda::params

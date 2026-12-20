// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Parameter definitions and the lock-free parameter store shared by the audio thread, the interface and
// the host. Plain values everywhere (dB, Hz, %, ...); conversion to the host's 0..1 range lives here.
#pragma once

#include "Choices.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace blenda::params {

enum class Scale : uint8_t { Lin, Log, Int, Bool, Choice };
enum class Unit : uint8_t { None, Db, Hz, Sec, Ms, Pct, St, Ct, Deg };

struct Def {
    const char* id;
    const char* name;
    float minValue, maxValue, defaultValue;
    Scale scale;
    Unit unit;
    const char* const* choices;
    int numChoices() const noexcept { return scale == Scale::Choice ? int(maxValue - minValue) + 1 : 0; }
    bool discrete() const noexcept { return scale == Scale::Int || scale == Scale::Bool || scale == Scale::Choice; }
};

enum LayerParam : int {
#define P(e, id, name, lo, hi, def, sc, un, ch) e,
#include "LayerParams.def"
#undef P
    kNumLayerParams
};

enum GlobalParam : int {
#define G(e, id, name, lo, hi, def, sc, un, ch) e,
#include "GlobalParams.def"
#undef G
    kNumGlobalParams
};

inline constexpr int kNumLayers = 4;

inline constexpr Def kLayerDefs[kNumLayerParams] = {
#define P(e, id, name, lo, hi, def, sc, un, ch) { id, name, float(lo), float(hi), float(def), Scale::sc, Unit::un, ch },
#include "LayerParams.def"
#undef P
};

inline constexpr Def kGlobalDefs[kNumGlobalParams] = {
#define G(e, id, name, lo, hi, def, sc, un, ch) { id, name, float(lo), float(hi), float(def), Scale::sc, Unit::un, ch },
#include "GlobalParams.def"
#undef G
};

// Flat index over everything: globals first, then layer 1..4.
inline constexpr int kNumParams = kNumGlobalParams + kNumLayers * kNumLayerParams;
inline constexpr int globalIndex(GlobalParam g) noexcept { return int(g); }
inline constexpr int layerIndex(int layer, LayerParam p) noexcept { return kNumGlobalParams + layer * kNumLayerParams + int(p); }
inline const Def& defOf(int flat) noexcept {
    return flat < kNumGlobalParams ? kGlobalDefs[flat] : kLayerDefs[(flat - kNumGlobalParams) % kNumLayerParams];
}
inline int layerOf(int flat) noexcept { return flat < kNumGlobalParams ? -1 : (flat - kNumGlobalParams) / kNumLayerParams; }

// Full id of a flat index, e.g. "l2.f.cutoff" or "macro3". buf >= 32 bytes.
void fullId(int flat, char* buf, std::size_t size) noexcept;
int indexOfId(const char* fullId) noexcept;   // -1 if unknown

float clampPlain(const Def& d, float v) noexcept;
float toNorm(const Def& d, float plain) noexcept;
float fromNorm(const Def& d, float norm) noexcept;
void format(const Def& d, float plain, char* buf, std::size_t size) noexcept;
bool parse(const Def& d, const char* text, float& out) noexcept;

// Lock-free store. Any thread writes; the audio thread reads plain values each block.
class Store {
public:
    Store() noexcept { resetToDefaults(); }
    void resetToDefaults() noexcept { for (int i = 0; i < kNumParams; ++i) set(i, defOf(i).defaultValue); }
    void set(int flat, float plain) noexcept {
        v_[size_t(flat)].store(clampPlain(defOf(flat), plain), std::memory_order_relaxed);
        version_.fetch_add(1u, std::memory_order_release);
    }
    float get(int flat) const noexcept { return v_[size_t(flat)].load(std::memory_order_relaxed); }
    float layer(int l, LayerParam p) const noexcept { return get(layerIndex(l, p)); }
    float global(GlobalParam g) const noexcept { return get(globalIndex(g)); }
    void setLayer(int l, LayerParam p, float v) noexcept { set(layerIndex(l, p), v); }
    void setGlobal(GlobalParam g, float v) noexcept { set(globalIndex(g), v); }
    uint32_t version() const noexcept { return version_.load(std::memory_order_acquire); }

private:
    std::array<std::atomic<float>, size_t(kNumParams)> v_ {};
    std::atomic<uint32_t> version_ { 0u };
};

} // namespace blenda::params

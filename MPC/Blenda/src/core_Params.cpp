// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "blenda/params/Params.h"

#include <cstdio>
#include <cstdlib>

namespace blenda::params {

void fullId(int flat, char* buf, std::size_t size) noexcept {
    const int l = layerOf(flat);
    if (l < 0) std::snprintf(buf, size, "%s", kGlobalDefs[flat].id);
    else std::snprintf(buf, size, "l%d.%s", l + 1, defOf(flat).id);
}

int indexOfId(const char* id) noexcept {
    char buf[48];
    for (int i = 0; i < kNumParams; ++i) {
        fullId(i, buf, sizeof(buf));
        if (std::strcmp(buf, id) == 0) return i;
    }
    return -1;
}

float clampPlain(const Def& d, float v) noexcept {
    if (!(v == v)) v = d.defaultValue;   // NaN guard
    v = std::clamp(v, d.minValue, d.maxValue);
    if (d.discrete()) v = std::round(v);
    return v;
}

float toNorm(const Def& d, float plain) noexcept {
    plain = clampPlain(d, plain);
    if (d.maxValue <= d.minValue) return 0.f;
    if (d.scale == Scale::Log) return std::log(plain / d.minValue) / std::log(d.maxValue / d.minValue);
    return (plain - d.minValue) / (d.maxValue - d.minValue);
}

float fromNorm(const Def& d, float n) noexcept {
    n = std::clamp(n, 0.f, 1.f);
    float v = d.scale == Scale::Log ? d.minValue * std::pow(d.maxValue / d.minValue, n)
                                    : d.minValue + n * (d.maxValue - d.minValue);
    return clampPlain(d, v);
}

void format(const Def& d, float v, char* buf, std::size_t size) noexcept {
    v = clampPlain(d, v);
    switch (d.scale) {
    case Scale::Bool: std::snprintf(buf, size, "%s", v > 0.5f ? "On" : "Off"); return;
    case Scale::Choice: std::snprintf(buf, size, "%s", d.choices[int(v - d.minValue)]); return;
    default: break;
    }
    switch (d.unit) {
    case Unit::Db: std::snprintf(buf, size, v <= -60.f ? "-inf dB" : "%+.1f dB", double(v)); return;
    case Unit::Hz:
        if (v >= 1000.f) std::snprintf(buf, size, "%.2f kHz", double(v) / 1000.0);
        else std::snprintf(buf, size, v < 10.f ? "%.2f Hz" : "%.0f Hz", double(v));
        return;
    case Unit::Sec:
        if (v < 1.f) std::snprintf(buf, size, "%.0f ms", double(v) * 1000.0);
        else std::snprintf(buf, size, "%.2f s", double(v));
        return;
    case Unit::Ms: std::snprintf(buf, size, "%.0f ms", double(v)); return;
    case Unit::Pct: std::snprintf(buf, size, "%.0f%%", double(v)); return;
    case Unit::St: std::snprintf(buf, size, "%+.0f st", double(v)); return;
    case Unit::Ct: std::snprintf(buf, size, "%+.0f ct", double(v)); return;
    case Unit::Deg: std::snprintf(buf, size, "%.0f deg", double(v)); return;
    case Unit::None: break;
    }
    if (d.scale == Scale::Int) std::snprintf(buf, size, "%.0f", double(v));
    else std::snprintf(buf, size, "%.2f", double(v));
}

bool parse(const Def& d, const char* text, float& out) noexcept {
    if (d.scale == Scale::Choice) {
        for (int i = 0; i < d.numChoices(); ++i)
            if (std::strcmp(d.choices[i], text) == 0) { out = d.minValue + float(i); return true; }
    }
    if (d.scale == Scale::Bool) {
        if (!std::strcmp(text, "On")) { out = 1.f; return true; }
        if (!std::strcmp(text, "Off")) { out = 0.f; return true; }
    }
    char* end = nullptr;
    double v = std::strtod(text, &end);
    if (end == text) return false;
    while (*end == ' ') ++end;
    if ((*end == 'k' || *end == 'K') && d.unit == Unit::Hz) v *= 1000.0;
    if (*end == 'm' && end[1] == 's' && d.unit == Unit::Sec) v /= 1000.0;
    out = clampPlain(d, float(v));
    return true;
}

} // namespace blenda::params

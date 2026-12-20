// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "blenda/engine/Preset.h"

#include "blenda/engine/Engines.h"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>

namespace blenda::engine {

using namespace params;

const char* defaultMacroName(int macro) noexcept {
    static const char* const n[Synth::kMacros] = { "Tone", "Attack", "Release", "Space", "Blend", "Motion", "Character", "Width" };
    return macro >= 0 && macro < Synth::kMacros ? n[macro] : "";
}

// ---------------------------------------------------------------- a small JSON reader (objects, arrays,
// strings, numbers, booleans, null) - enough for presets, strict about structure
namespace {
struct JVal {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    double num = 0;
    bool b = false;
    std::string str;
    std::vector<JVal> arr;
    std::vector<std::pair<std::string, JVal>> obj;
    const JVal* get(const std::string& k) const {
        for (const auto& kv : obj) if (kv.first == k) return &kv.second;
        return nullptr;
    }
};

struct JParser {
    const std::string& s;
    size_t i = 0;
    std::string err;
    explicit JParser(const std::string& t) : s(t) {}
    void ws() { while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i; }
    bool fail(const char* m) { if (err.empty()) err = std::string(m) + " at offset " + std::to_string(i); return false; }
    bool str(std::string& out) {
        if (i >= s.size() || s[i] != '"') return fail("expected string");
        ++i;
        out.clear();
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c == '\\' && i < s.size()) {
                const char e = s[i++];
                switch (e) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    if (i + 4 > s.size()) return fail("bad escape");
                    const unsigned cp = unsigned(std::strtoul(s.substr(i, 4).c_str(), nullptr, 16));
                    i += 4;
                    if (cp < 0x80) out += char(cp);
                    else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); }
                    else { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
                    break;
                }
                default: out += e; break;
                }
            } else {
                out += c;
            }
        }
        if (i >= s.size()) return fail("unterminated string");
        ++i;
        return true;
    }
    bool value(JVal& v, int depth = 0) {
        if (depth > 32) return fail("nesting too deep");
        ws();
        if (i >= s.size()) return fail("unexpected end");
        const char c = s[i];
        if (c == '{') {
            v.type = JVal::Obj;
            ++i; ws();
            if (i < s.size() && s[i] == '}') { ++i; return true; }
            for (;;) {
                ws();
                std::string k;
                if (!str(k)) return false;
                ws();
                if (i >= s.size() || s[i] != ':') return fail("expected ':'");
                ++i;
                JVal child;
                if (!value(child, depth + 1)) return false;
                v.obj.emplace_back(std::move(k), std::move(child));
                ws();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == '}') { ++i; return true; }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            v.type = JVal::Arr;
            ++i; ws();
            if (i < s.size() && s[i] == ']') { ++i; return true; }
            for (;;) {
                JVal child;
                if (!value(child, depth + 1)) return false;
                v.arr.push_back(std::move(child));
                ws();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == ']') { ++i; return true; }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') { v.type = JVal::Str; return str(v.str); }
        if (s.compare(i, 4, "true") == 0) { v.type = JVal::Bool; v.b = true; i += 4; return true; }
        if (s.compare(i, 5, "false") == 0) { v.type = JVal::Bool; i += 5; return true; }
        if (s.compare(i, 4, "null") == 0) { v.type = JVal::Null; i += 4; return true; }
        char* end = nullptr;
        v.num = std::strtod(s.c_str() + i, &end);
        if (end == s.c_str() + i) return fail("unexpected character");
        v.type = JVal::Num;
        i = size_t(end - s.c_str());
        return true;
    }
};

std::string esc(const std::string& t) {
    std::string o;
    for (char c : t) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (c == '\n') o += "\\n";
        else if (static_cast<unsigned char>(c) < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += c;
    }
    return o;
}

std::string num(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.6g", double(v));
    return b;
}
} // namespace

bool Preset::parse(const std::string& json, std::string* error) {
    JParser p(json);
    JVal root;
    if (!p.value(root) || root.type != JVal::Obj) {
        if (error) *error = p.err.empty() ? "not a JSON object" : p.err;
        return false;
    }
    *this = Preset {};
    auto s = [&](const char* k) { const JVal* v = root.get(k); return v && v->type == JVal::Str ? v->str : std::string(); };
    name = s("name"); category = s("category"); author = s("author"); comment = s("comment");
    if (const JVal* t = root.get("tags"))
        for (const auto& x : t->arr) if (x.type == JVal::Str) tags.push_back(x.str);
    if (const JVal* ps = root.get("params")) {
        for (const auto& kv : ps->obj) {
            if (kv.second.type == JVal::Num) params.emplace_back(kv.first, float(kv.second.num));
            else if (kv.second.type == JVal::Bool) params.emplace_back(kv.first, kv.second.b ? 1.f : 0.f);
        }
    }
    if (const JVal* src = root.get("sources"))
        for (const auto& kv : src->obj)
            if (kv.first.size() == 2 && kv.first[0] == 'l' && kv.first[1] >= '1' && kv.first[1] < char('1' + kNumLayers)
                && kv.second.type == JVal::Str)
                sources[kv.first[1] - '1'] = kv.second.str;
    if (const JVal* ms = root.get("macros"))
        for (const auto& m : ms->arr) {
            Macro mc;
            if (const JVal* v = m.get("macro")) mc.macro = int(v->num);
            if (const JVal* v = m.get("param")) mc.param = v->str;
            if (const JVal* v = m.get("depth")) mc.depth = float(v->num);
            if (mc.macro >= 1 && mc.macro <= Synth::kMacros && !mc.param.empty()) macros.push_back(mc);
        }
    if (const JVal* mn = root.get("macroNames"))
        for (size_t k = 0; k < mn->arr.size() && k < size_t(Synth::kMacros); ++k)
            if (mn->arr[k].type == JVal::Str) macroNames[k] = mn->arr[k].str;
    return true;
}

bool Preset::load(const std::string& path, std::string* error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) { if (error) *error = path + ": cannot open"; return false; }
    std::stringstream ss;
    ss << in.rdbuf();
    if (!parse(ss.str(), error)) { if (error) *error = path + ": " + *error; return false; }
    return true;
}

std::string Preset::toJson() const {
    std::ostringstream o;
    o << "{\n  \"name\": \"" << esc(name) << "\",\n  \"category\": \"" << esc(category) << "\",\n";
    if (!author.empty()) o << "  \"author\": \"" << esc(author) << "\",\n";
    if (!comment.empty()) o << "  \"comment\": \"" << esc(comment) << "\",\n";
    o << "  \"tags\": [";
    for (size_t k = 0; k < tags.size(); ++k) o << (k ? ", " : "") << '"' << esc(tags[k]) << '"';
    o << "],\n  \"params\": {";
    for (size_t k = 0; k < params.size(); ++k)
        o << (k ? ",\n    " : "\n    ") << '"' << esc(params[k].first) << "\": " << num(params[k].second);
    o << "\n  },\n  \"sources\": {";
    bool first = true;
    for (int l = 0; l < kNumLayers; ++l)
        if (!sources[l].empty()) { o << (first ? "" : ", ") << "\"l" << (l + 1) << "\": \"" << esc(sources[l]) << '"'; first = false; }
    o << "},\n  \"macros\": [";
    for (size_t k = 0; k < macros.size(); ++k)
        o << (k ? ",\n    " : "\n    ") << "{ \"macro\": " << macros[k].macro << ", \"param\": \"" << esc(macros[k].param)
          << "\", \"depth\": " << num(macros[k].depth) << " }";
    o << (macros.empty() ? "" : "\n  ") << "],\n  \"macroNames\": [";
    for (int k = 0; k < Synth::kMacros; ++k)
        o << (k ? ", " : "") << '"' << esc(macroNames[k].empty() ? defaultMacroName(k) : macroNames[k]) << '"';
    o << "]\n}\n";
    return o.str();
}

bool Preset::save(const std::string& path) const {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << toJson();
    return bool(out);
}

Preset Preset::capture(const Synth& synth, const SampleBank* bank) {
    Preset p;
    const Synth& s = synth;
    char id[64];
    for (int i = 0; i < kNumParams; ++i) {
        const float v = s.params().get(i);
        if (v == defOf(i).defaultValue) continue;   // defaults are implied
        fullId(i, id, sizeof id);
        p.params.emplace_back(id, v);
    }
    for (int l = 0; l < kNumLayers; ++l) {
        const int eng = int(s.params().layer(l, params::Engine) + 0.5f), src = int(s.params().layer(l, Source) + 0.5f);
        if (eng == kSample && bank && src < bank->numInstruments()) p.sources[l] = bank->instrument(src).name;
        else if (eng == kGranular) {
            if (src < numGrainTables()) p.sources[l] = std::string("table:") + grainTableName(src);
            else if (bank && src - numGrainTables() < bank->numInstruments()) p.sources[l] = bank->instrument(src - numGrainTables()).name;
        }
    }
    for (int m = 0; m < Synth::kMacros; ++m)
        for (int k = 0; k < Synth::kTargetsPerMacro; ++k) {
            const MacroTarget t = synth.macroTarget(m, k);
            if (t.param < 0) continue;
            fullId(t.param, id, sizeof id);
            p.macros.push_back({ m + 1, id, t.depth });
        }
    return p;
}

namespace {
// Sets a layer's Source from a source name; optionally loads the instrument.
void resolveSource(params::Store& st, SampleBank* bank, int layer, const std::string& src, std::vector<std::string>* warnings,
                   bool loadNow) {
    if (src.empty()) return;
    const int eng = int(st.layer(layer, params::Engine) + 0.5f);
    if (src.rfind("table:", 0) == 0) {
        const std::string t = src.substr(6);
        int found = -1;
        for (int k = 0; k < numGrainTables(); ++k) if (t == grainTableName(k)) found = k;
        if (found < 0) { if (warnings) warnings->push_back("unknown grain table " + t); return; }
        st.setLayer(layer, Source, float(found));
        return;
    }
    const int inst = bank ? bank->find(src) : -1;
    if (inst < 0) { if (warnings) warnings->push_back("missing instrument " + src); return; }
    std::string err;
    if (loadNow && !bank->load(inst, &err) && warnings) warnings->push_back(err);
    st.setLayer(layer, Source, float(eng == kGranular ? numGrainTables() + inst : inst));
}
} // namespace

int Preset::numLayersUsed() const noexcept {
    int n = 0;
    for (int l = 0; l < kNumLayers; ++l) {
        float on = l == 0 ? 1.f : 0.f;
        const std::string id = "l" + std::to_string(l + 1) + ".on";
        for (const auto& kv : params) if (kv.first == id) on = kv.second;
        n += on > 0.5f;
    }
    return n;
}

int loadInstrumentsInUse(const Synth& synth, SampleBank& bank) {
    int loaded = 0;
    for (int l = 0; l < kNumLayers; ++l) {
        if (synth.params().layer(l, On) < 0.5f) continue;
        const int eng = int(synth.params().layer(l, params::Engine) + 0.5f), src = int(synth.params().layer(l, Source) + 0.5f);
        int inst = -1;
        if (eng == kSample) inst = src;
        else if (eng == kGranular && src >= numGrainTables()) inst = src - numGrainTables();
        if (inst >= 0 && inst < bank.numInstruments() && !bank.ready(inst) && bank.load(inst)) ++loaded;
    }
    return loaded;
}

void Preset::applyLayer(Synth& synth, SampleBank* bank, int fromLayer, int toLayer, std::vector<std::string>* warnings,
                        bool loadNow) const {
    auto& st = synth.params();
    for (int p = 0; p < kNumLayerParams; ++p) st.setLayer(toLayer, LayerParam(p), kLayerDefs[p].defaultValue);
    const std::string from = "l" + std::to_string(fromLayer + 1) + ".";
    for (const auto& kv : params) {
        if (kv.first.rfind(from, 0) != 0) continue;
        const std::string target = "l" + std::to_string(toLayer + 1) + "." + kv.first.substr(from.size());
        const int i = indexOfId(target.c_str());
        if (i < 0) { if (warnings) warnings->push_back("unknown parameter " + kv.first); continue; }
        st.set(i, kv.second);
    }
    st.setLayer(toLayer, On, 1.f);
    resolveSource(st, bank, toLayer, sources[fromLayer], warnings, loadNow);
}

void Preset::apply(Synth& synth, SampleBank* bank, std::vector<std::string>* warnings, bool loadNow) const {
    auto& st = synth.params();
    st.resetToDefaults();
    for (const auto& kv : params) {
        const int i = indexOfId(kv.first.c_str());
        if (i < 0) { if (warnings) warnings->push_back("unknown parameter " + kv.first); continue; }
        st.set(i, kv.second);
    }
    for (int l = 0; l < kNumLayers; ++l) resolveSource(st, bank, l, sources[l], warnings, loadNow);
    for (int m = 0; m < Synth::kMacros; ++m)
        for (int k = 0; k < Synth::kTargetsPerMacro; ++k) synth.setMacroTarget(m, k, {});
    int used[Synth::kMacros] = {};
    for (const auto& mc : macros) {
        const int i = indexOfId(mc.param.c_str());
        const int m = mc.macro - 1;
        if (i < 0 || layerOf(i) < 0) { if (warnings) warnings->push_back("bad macro target " + mc.param); continue; }
        if (used[m] >= Synth::kTargetsPerMacro) { if (warnings) warnings->push_back("too many targets on a macro"); continue; }
        synth.setMacroTarget(m, used[m]++, { i, mc.depth });
    }
}

} // namespace blenda::engine

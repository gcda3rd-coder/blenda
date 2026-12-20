# SPDX-License-Identifier: AGPL-3.0-or-later
# Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
#
# Defines Blenda's factory presets: 25 categories x 20. Writes Presets/<Category>/<Name>.json.
#   python3 Tools/presets/make_presets.py <out_dir>
# Level matching is a separate step (level_presets.py), which renders every preset and trims master volume.
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PARAMS = {p["id"]: p for p in json.load(open(os.path.join(HERE, "params.json")))}

ENGINES = ["Analog", "Sample", "Granular", "Pluck", "Mallet", "FM", "Organ", "Choir"]
ENGINE_CONTROLS = {
    "Sample": ["Start", "Tone", "Width", "Loop", "Reverse", "Key Track", "Vel Tone", "Vel Blend"],
    "Granular": ["Position", "Spray", "Grain Size", "Density", "Pitch Spray", "Scan", "Spread", "Reverse"],
    "Pluck": ["Brightness", "Decay", "Damping", "Pick Pos", "Body", "Detune", "Pick Hard", "Mute"],
    "Mallet": ["Model", "Hardness", "Decay", "Damping", "Stretch", "Strike Pos", "Spread", "Noise"],
    "FM": ["Algorithm", "Ratio A", "Index A", "Ratio B", "Index B", "Feedback", "Mod Decay", "Detune"],
    "Organ": ["16'", "5 1/3'", "8'", "4'", "2 2/3'", "2'", "1 3/5'", "1'"],
    "Choir": ["Vowel", "Breath", "Singers", "Spread", "Humanize", "Voice Type", "Brightness", "Vowel Move"],
}
ENGINE_DEFAULTS = {
    "Analog": [50] * 8,
    "Sample": [0, 50, 50, 100, 0, 100, 50, 100],
    "Granular": [30, 10, 35, 50, 5, 50, 50, 0],
    "Pluck": [60, 55, 45, 22, 40, 20, 50, 60],
    "Mallet": [0, 50, 50, 50, 50, 22, 40, 10],
    "FM": [2, 6, 30, 50, 20, 0, 40, 10],
    "Organ": [100, 100, 100, 0, 0, 0, 0, 0],
    "Choir": [0, 15, 60, 40, 40, 50, 50, 20],
}
MALLETS = ["Marimba", "Vibraphone", "Glockenspiel", "Kalimba", "Tubular Bell", "Church Bell", "Glass", "Steel Pan"]
FM_RATIOS = [0.5, 1, 1.5, 2, 2.5, 3, 3.5, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14]
VOWELS = {"a": 0, "e": 25, "i": 50, "o": 75, "u": 100}
VOICES = {"bass": 0, "tenor": 33, "alto": 67, "soprano": 100}
TABLES = ["Glass", "Breath Choir", "Bowed", "Metal", "Air", "Pulse Sweep"]


def spec(pid):
    """Parameter spec; layers 2-4 share layer 1's definitions."""
    return PARAMS.get(re.sub(r"^l[1-4]\.", "l1.", pid))


def choice(pid, v):
    p = spec(pid)
    if isinstance(v, str):
        if v not in p["choices"]:
            raise ValueError(f"{pid}: '{v}' not in {p['choices']}")
        return p["choices"].index(v)
    if isinstance(v, bool):
        return 1 if v else 0
    if not (p["min"] - 1e-9 <= v <= p["max"] + 1e-9):
        raise ValueError(f"{pid}: {v} outside {p['min']}..{p['max']}")
    return v


# ---------------------------------------------------------------- layer builders
def layer(engine, src=None, ectl=None, **kv):
    """kv keys are parameter ids without the 'lN.' prefix, with '.' written as '_' (f_cutoff -> f.cutoff).
    Engine controls (by name) come from shared groups (kv['e']) and the call's own e=..., the call winning."""
    ee = dict(kv.pop("e", None) or {})
    ee.update(ectl or {})
    d = {"engine": engine, "src": src, "e": ee, "p": {}}
    for k, v in kv.items():
        d["p"][k] = v
    return d


def fx(slot, kind, p1=50, p2=50, p3=50, mix=35):
    return {f"fx{slot}_type": kind, f"fx{slot}_p1": p1, f"fx{slot}_p2": p2, f"fx{slot}_p3": p3, f"fx{slot}_mix": mix}


def apply_dicts(base, ds, kv):
    for d in ds:
        base.update(d)
    base.update(kv)
    return base


def sample(inst, *ds, e=None, **kv):
    base = dict(f_type="Off", a_att=0.001, a_dec=1.0, a_sus=100, a_rel=0.5, velAmp=85, send1=15, voices=32)
    apply_dicts(base, ds, kv)
    return layer("Sample", inst, e, **base)


def analog(*ds, **kv):
    base = dict(voices=16)
    apply_dicts(base, ds, kv)
    return layer("Analog", None, None, **base)


def pluck(*ds, e=None, **kv):
    base = dict(f_type="Off", a_att=0.001, a_sus=100, a_rel=0.35, velAmp=80, voices=16)
    apply_dicts(base, ds, kv)
    return layer("Pluck", None, e, **base)


def mallet(model, *ds, e=None, **kv):
    ee = {"Model": (MALLETS.index(model) + 0.5) / len(MALLETS) * 100}
    ee.update(e or {})
    base = dict(f_type="Off", a_att=0.001, a_sus=100, a_rel=1.2, velAmp=85, voices=24)
    apply_dicts(base, ds, kv)
    return layer("Mallet", None, ee, **base)


def fm(algo, ra, ia, rb, ib, *ds, e=None, **kv):
    ee = {"Algorithm": (algo + 0.5) / 6 * 100, "Ratio A": FM_RATIOS.index(ra) / 16 * 100, "Index A": ia,
          "Ratio B": FM_RATIOS.index(rb) / 16 * 100, "Index B": ib}
    ee.update(e or {})
    base = dict(f_type="Off", voices=16)
    apply_dicts(base, ds, kv)
    return layer("FM", None, ee, **base)


def organ(bars, *ds, e=None, **kv):
    """bars: drawbar string like '888000000' (Hammond order 16' 5 1/3' 8' 4' 2 2/3' 2' 1 3/5' 1 1/3' 1');
    Blenda has the first seven and 1', so the 8th digit (1 1/3') is folded into 1'."""
    b = [int(c) for c in bars.ljust(9, "0")]
    vals = [b[0], b[1], b[2], b[3], b[4], b[5], b[6], max(b[7], b[8])]
    ee = {n: v * 12.5 for n, v in zip(ENGINE_CONTROLS["Organ"], vals)}
    ee.update(e or {})
    base = dict(f_type="Off", a_att=0.003, a_sus=100, a_rel=0.06, velAmp=0, voices=32)
    apply_dicts(base, ds, kv)
    return layer("Organ", None, ee, **base)


def choir(vowel="a", voice="tenor", *ds, e=None, **kv):
    ee = {"Vowel": VOWELS[vowel] if isinstance(vowel, str) else vowel, "Voice Type": VOICES[voice] if isinstance(voice, str) else voice}
    ee.update(e or {})
    base = dict(f_type="Off", a_att=0.25, a_sus=100, a_rel=1.0, velAmp=40, voices=16, send1=35)
    apply_dicts(base, ds, kv)
    return layer("Choir", None, ee, **base)


def gran(src, *ds, e=None, **kv):
    base = dict(f_type="Off", a_att=0.6, a_sus=100, a_rel=1.8, velAmp=30, voices=12, send1=35)
    apply_dicts(base, ds, kv)
    return layer("Granular", ("table:" + src) if src in TABLES else src, e, **base)


# ---------------------------------------------------------------- presets
class Preset:
    def __init__(self, cat, name, layers, g=None, tags=(), comment="", mnames=None, macros=None, phrase=None):
        self.cat, self.name, self.layers, self.g = cat, name, layers, dict(g or {})
        self.tags, self.comment, self.mnames, self.macros, self.phrase = list(tags), comment, mnames, macros, phrase

    def params(self):
        out = {}
        for k, v in self.g.items():
            pid = k.replace("_", ".")
            out[pid] = choice(pid, v)
        for i, L in enumerate(self.layers):
            n = i + 1
            pre = f"l{n}."
            out[pre + "on"] = 1
            out[pre + "engine"] = ENGINES.index(L["engine"])
            ed = list(ENGINE_DEFAULTS[L["engine"]])
            names = ENGINE_CONTROLS.get(L["engine"], [])
            for key, val in L["e"].items():
                ed[names.index(key)] = val
            for k in range(8):
                if L["engine"] != "Analog":
                    out[pre + f"e{k + 1}"] = round(float(ed[k]), 3)
            for k, v in L["p"].items():
                pid = pre + k.replace("_", ".")
                if spec(pid) is None:
                    raise KeyError(f"{self.cat}/{self.name}: unknown parameter {pid}")
                out[pid] = choice(pid, v)
        # layers beyond those defined are off (default l1.on=1 is the only default-on layer)
        for n in range(len(self.layers) + 1, 5):
            out[f"l{n}.on"] = 0
        return out

    def auto_macros(self, P):
        """Eight useful macros for any preset, built from what its layers use."""
        m = {k: [] for k in range(1, 9)}
        for i, L in enumerate(self.layers):
            pre = f"l{i + 1}."
            eng = L["engine"]
            filt = P.get(pre + "f.type", 1) != 0
            # 1 Tone (brighter)
            if filt:
                m[1].append((pre + "f.cutoff", 0.35))
            elif eng in ("Sample",):
                m[1].append((pre + "e2", 0.35))
            elif eng == "Pluck":
                m[1].append((pre + "e1", 0.35))
            elif eng == "Mallet":
                m[1].append((pre + "e2", 0.35))
            elif eng == "FM":
                m[1].append((pre + "e3", 0.3))
            elif eng == "Choir":
                m[1].append((pre + "e7", 0.35))
            elif eng == "Organ":
                m[1].append((pre + "e6", 0.5))
            elif eng == "Granular":
                m[1].append((pre + "f.cutoff", 0.3))
            m[2].append((pre + "a.att", 0.3))
            m[3].append((pre + "a.rel", 0.3))
            m[4].append((pre + "send1", 0.5))
            if i == 0 and len(self.layers) > 1:
                m[5].append((pre + "volume", -0.15))
            elif i > 0:
                m[5].append((pre + "volume", 0.12))
            if eng == "Granular":
                m[6].append((pre + "e6", 0.3))
            elif filt:
                m[6].append((pre + "lfo1.cutoff", 0.4))
            else:
                m[6].append((pre + "lfo1.amp", 0.35))
            if P.get(pre + "fx1.type", 0) != 0:
                m[7].append((pre + "fx1.mix", 0.5))
            else:
                m[7].append((pre + "f.drive", 0.4) if filt else (pre + "send2", 0.4))
            if eng == "Analog":
                m[8].append((pre + "uni.detune", 0.3))
            elif eng == "Sample":
                m[8].append((pre + "e3", 0.3))
            elif eng == "Choir":
                m[8].append((pre + "e4", 0.4))
            elif eng == "Granular":
                m[8].append((pre + "e7", 0.4))
            elif eng == "Pluck":
                m[8].append((pre + "e6", 0.4))
            elif eng == "FM":
                m[8].append((pre + "e8", 0.4))
            else:
                m[8].append((pre + "pan", 0.0))
        out = []
        for k in range(1, 9):
            for pid, d in m[k][:4]:
                if d != 0:
                    out.append({"macro": k, "param": pid, "depth": d})
        return out

    def to_json(self):
        P = self.params()
        macros = self.macros if self.macros is not None else self.auto_macros(P)
        srcs = {f"l{i + 1}": L["src"] for i, L in enumerate(self.layers) if L["src"]}
        return {
            "name": self.name, "category": self.cat, "author": "Blenda Factory", "comment": self.comment,
            "tags": self.tags, "phrase": self.phrase or PHRASES.get(self.cat, "chords"),
            "params": P, "sources": srcs, "macros": macros,
            "macroNames": self.mnames or ["Tone", "Attack", "Release", "Space", "Blend", "Motion", "Character", "Width"],
        }


PHRASES = {
    "Pianos": "keys", "Electric Pianos": "keys", "Keyboards": "keys", "Pitched Percussion": "keys", "Bells": "keys",
    "Plucks": "keys", "AC Guitars": "keys", "EL Guitars": "keys", "Strings": "pad", "Pads Slow": "pad",
    "Pads Bright": "pad", "Pads Warm": "pad", "Pads Moving": "pad", "Choirs": "pad", "Brass": "chords",
    "FX": "pad", "Synth-Bass Sub": "bass", "Synth-Bass Drone": "bass", "Synth-Bass": "bass", "Bass Guitars": "bass",
    "Classic Leads": "lead", "Hard Leads": "lead", "Soft Leads": "lead", "Oscillators": "lead", "Percussion": "drums",
}

ALL = []


def add(cat, name, layers, **kw):
    ALL.append(Preset(cat, name, layers, **kw))


# common effect settings
CHORUS = fx(1, "Chorus", 45, 35, 50, 40)
ENSEMBLE = fx(1, "Ensemble", 55, 40, 50, 55)
PHASER = fx(1, "Phaser", 60, 25, 40, 45)
TREM = fx(1, "Tremolo", 40, 45, 0, 100)
DRIVE = fx(2, "Drive", 30, 20, 65, 45)
COMP = fx(3, "Compressor", 45, 50, 50, 100)
ROOM = dict(rev_size=35, rev_damp=55, rev_predelay=8)
HALL = dict(rev_size=72, rev_damp=45, rev_predelay=25)
CATHEDRAL = dict(rev_size=92, rev_damp=35, rev_predelay=40)


def o(base, **over):
    d = dict(base)
    d.update(over)
    return d


def merge(*ds):
    out = {}
    for d in ds:
        out.update(d)
    return out


# ================================================================ 1 Pianos
C = "Pianos"
add(C, "Concert Steinway", [sample("Steinway Grand", send1=22)], g=HALL, tags=["grand", "classical"])
add(C, "Kawai Studio Grand", [sample("Kawai Grand", send1=14)], g=ROOM, tags=["grand", "pop"])
add(C, "Bright Pop Grand", [sample("Kawai Grand", e={"Tone": 72, "Vel Tone": 70}, eq_high=3, *[COMP])], g=ROOM, tags=["bright", "pop"])
add(C, "Warm Ballad Grand", [sample("Steinway Grand", e={"Tone": 35}, send1=30, eq_low=2)], g=HALL, tags=["warm", "ballad"])
add(C, "Felt Piano", [sample("Yamaha Upright", e={"Tone": 18, "Vel Tone": 20}, f_type="LP12", f_cutoff=1800, f_key=40, f_env=0, velAmp=60, a_rel=0.9, send1=30)],
    g=ROOM, tags=["soft", "intimate", "felt"])
add(C, "Upright Parlour", [sample("Yamaha Upright", send1=12)], g=ROOM, tags=["upright"])
add(C, "Old Upright", [sample("Upright Piano", send1=18, eq_mid=2, eq_midFreq=900)], g=ROOM, tags=["upright", "vintage"])
add(C, "Honky Tonk", [sample("Yamaha Upright", fine=-9, pan=-30, send1=10), sample("Yamaha Upright", fine=11, pan=30, send1=10)],
    g=ROOM, tags=["detuned", "saloon"])
add(C, "Lo-Fi Keys", [sample("Upright Piano", e={"Tone": 25}, f_type="LP12", f_cutoff=3200, f_env=0, *[fx(1, "Bitcrush", 30, 15, 35, 45)], *[fx(2, "Tremolo", 15, 20, 0, 100)])],
    g=ROOM, tags=["lofi", "hiphop"])
add(C, "Piano and Strings", [sample("Steinway Grand", send1=22), sample("Violin Section", volume=-14, a_att=0.25, a_rel=1.2, send1=40),
                             sample("Cello Section", volume=-15, a_att=0.3, a_rel=1.2, keyHi=60, send1=40)], g=HALL, tags=["layer", "cinematic"])
add(C, "Piano Pad Layer", [sample("Kawai Grand", send1=20), analog(o1_wave="Saw", unison=5, uni_detune=18, f_cutoff=1400, f_env=10, a_att=0.9, a_rel=2.0, volume=-18, *[CHORUS])],
    g=HALL, tags=["layer", "pad"])
add(C, "Grand and Bells", [sample("Steinway Grand", send1=20), mallet("Glockenspiel", transpose=12, volume=-20, e={"Hardness": 60, "Decay": 45})],
    g=HALL, tags=["layer", "sparkle"])
add(C, "Octave Grand", [sample("Kawai Grand"), sample("Kawai Grand", transpose=12, volume=-12, e={"Tone": 40})], g=ROOM, tags=["octave", "big"])
add(C, "Dark Cinematic Piano", [sample("Steinway Grand", e={"Tone": 22}, transpose=-12, send1=45, eq_low=3)], g=CATHEDRAL, tags=["dark", "cinematic"])
add(C, "Rock Piano", [sample("Kawai Grand", e={"Tone": 70, "Vel Tone": 80}, *[COMP], *[fx(2, "Drive", 12, 0, 75, 30)])], g=ROOM, tags=["rock", "bright"])
add(C, "Ambient Grand", [sample("Steinway Grand", send1=50, send2=20, a_rel=2.5), gran("Steinway Grand", e={"Grain Size": 70, "Density": 60, "Spray": 20}, volume=-14)],
    g=merge(CATHEDRAL, dict(dly_fb=45)), tags=["ambient", "granular"])
add(C, "Stage Grand", [sample("Kawai Grand", e={"Tone": 58}, send1=10, eq_low=-2, eq_high=2, *[COMP])], g=ROOM, tags=["live", "mix-ready"])
add(C, "Soft Lullaby", [sample("Steinway Grand", e={"Tone": 30}, velAmp=55, a_rel=1.5, send1=35, transpose=12)], g=HALL, tags=["soft", "high"])
add(C, "Prepared Piano", [sample("Yamaha Upright", e={"Tone": 40}), mallet("Kalimba", volume=-12, e={"Hardness": 75, "Decay": 25}, transpose=0)],
    g=ROOM, tags=["experimental", "percussive"])
add(C, "Split Bass and Grand", [sample("Bass Black", keyHi=52, transpose=-12, volume=-4), sample("Kawai Grand", keyLo=53)],
    g=ROOM, tags=["split", "bass"])

# ================================================================ 2 Electric Pianos
C = "Electric Pianos"
add(C, "Classic Rhodes", [sample("Rhodes Mk", send1=14, *[TREM])], g=ROOM, tags=["rhodes", "tremolo"])
add(C, "Rhodes Chorus", [sample("Rhodes Mk", send1=16, *[CHORUS])], g=ROOM, tags=["rhodes", "chorus"])
add(C, "Rhodes Phaser", [sample("Rhodes Mk", *[PHASER])], g=ROOM, tags=["rhodes", "70s"])
add(C, "Dirty Rhodes", [sample("Rhodes Mk", e={"Vel Tone": 80}, *[fx(1, "Drive", 40, 25, 55, 60)], *[fx(2, "Chorus", 30, 30, 50, 30)])], g=ROOM, tags=["drive", "rhodes"])
add(C, "Mellow Rhodes", [sample("Rhodes Mk", e={"Tone": 30}, velAmp=65, send1=22)], g=ROOM, tags=["soft", "rhodes"])
add(C, "Suitcase Stereo", [sample("Rhodes Mk", *[fx(1, "Auto-Pan", 70, 45, 0, 100)])], g=ROOM, tags=["rhodes", "autopan"])
add(C, "FM Piano Classic", [sample("FM Piano", send1=16, *[CHORUS])], g=ROOM, tags=["fm", "80s"])
add(C, "Tine EP", [fm(2, 1, 32, 14, 30, e={"Mod Decay": 32, "Detune": 18}, a_att=0.001, a_dec=3.5, a_sus=0, a_rel=0.6, velAmp=85, *[CHORUS])], g=ROOM, tags=["fm", "tine"])
add(C, "Glass EP", [fm(2, 1, 22, 14, 45, e={"Mod Decay": 45, "Detune": 25}, a_dec=4, a_sus=0, a_rel=0.8, *[ENSEMBLE]), sample("Rhodes Mk", volume=-10)], g=HALL, tags=["fm", "layer"])
add(C, "Hard Bark EP", [sample("Rhodes Mk", e={"Vel Tone": 100, "Tone": 70}, *[fx(1, "Drive", 55, 40, 60, 55)], *[COMP])], g=ROOM, tags=["bark", "funk"])
add(C, "Wurly Style", [fm(0, 1, 38, 2, 25, e={"Mod Decay": 25, "Feedback": 12}, a_dec=2.5, a_sus=25, a_rel=0.25, *[fx(1, "Tremolo", 30, 55, 0, 100)], *[fx(2, "Drive", 20, 30, 50, 35)])],
    g=ROOM, tags=["reed", "fm"])
add(C, "Rhodes and Pad", [sample("Rhodes Mk", *[TREM]), analog(o1_wave="Triangle", unison=3, f_cutoff=1600, a_att=0.7, a_rel=1.6, volume=-16, send1=40)], g=HALL, tags=["layer", "neo soul"])
add(C, "Neo Soul Keys", [sample("Rhodes Mk", e={"Tone": 42}, *[fx(1, "Chorus", 35, 25, 50, 35)], *[fx(2, "Tremolo", 20, 40, 0, 100)])], g=ROOM, tags=["neo soul"])
add(C, "Bell EP", [sample("Rhodes Mk"), fm(0, 3.5, 30, 1, 0, e={"Mod Decay": 40}, transpose=12, a_dec=2, a_sus=0, volume=-16)], g=ROOM, tags=["bell", "layer"])
add(C, "Lo-Fi EP", [sample("Rhodes Mk", e={"Tone": 25}, f_type="LP12", f_cutoff=2600, f_env=0, *[fx(1, "Bitcrush", 25, 10, 30, 40)], *[fx(2, "Chorus", 50, 15, 50, 45)])], g=ROOM, tags=["lofi"])
add(C, "Dream EP", [sample("Rhodes Mk", send1=55, send2=30, *[ENSEMBLE])], g=merge(CATHEDRAL, dict(dly_div="1/4D", dly_fb=40)), tags=["ambient"])
add(C, "Octave Tines", [fm(2, 1, 25, 14, 35, e={"Mod Decay": 30}, a_dec=3, a_sus=0), fm(2, 1, 20, 14, 30, transpose=12, volume=-10, a_dec=2.5, a_sus=0)], g=ROOM, tags=["fm", "octave"])
add(C, "Funk Clav EP", [sample("Clavisynth", *[fx(1, "Filter", 55, 30, 60, 60)], *[fx(2, "Drive", 25, 30, 60, 35)])], g=ROOM, tags=["funk"])
add(C, "Stage 73", [sample("Rhodes Mk", e={"Vel Tone": 75}, eq_low=2, eq_high=-1, *[fx(2, "Drive", 15, 20, 55, 30)])], g=ROOM, tags=["rhodes", "stage"])
add(C, "Toy EP", [fm(0, 7, 20, 1, 0, e={"Mod Decay": 20}, a_dec=1.2, a_sus=0, a_rel=0.4, transpose=12, send1=25)], g=ROOM, tags=["toy", "fm"])

# ================================================================ 3 Keyboards
C = "Keyboards"
ROT_SLOW = fx(1, "Rotary", 20, 50, 60, 100)
ROT_FAST = fx(1, "Rotary", 85, 50, 60, 100)
OD = fx(2, "Drive", 30, 15, 55, 40)
add(C, "Jazz Organ", [organ("888000000", *[ROT_SLOW])], g=ROOM, tags=["organ", "jazz"])
add(C, "Gospel Organ", [organ("888800000", *[ROT_FAST], *[OD])], g=ROOM, tags=["organ", "gospel"])
add(C, "Rock Organ", [organ("888600000", *[ROT_FAST], *[fx(2, "Drive", 55, 20, 55, 55)])], g=ROOM, tags=["organ", "rock"])
add(C, "Full Drawbars", [organ("888888888", *[ROT_SLOW], *[fx(2, "Drive", 25, 15, 55, 35)])], g=ROOM, tags=["organ", "full"])
add(C, "Soft Ballad Organ", [organ("008600000", *[ROT_SLOW], send1=25)], g=ROOM, tags=["organ", "soft"])
add(C, "Percussive B Style", [organ("888000000", *[ROT_SLOW]), organ("000080000", a_dec=0.25, a_sus=0, a_rel=0.05, volume=-6)], g=ROOM, tags=["organ", "percussion"])
add(C, "Church Pipe Organ", [sample("Pipe Organ", send1=45, a_rel=1.2)], g=CATHEDRAL, tags=["pipe", "church"])
add(C, "Soft Pipe Organ", [sample("Pipe Organ Soft", send1=40, a_rel=1.0)], g=CATHEDRAL, tags=["pipe", "soft"])
add(C, "Grand Pipes", [sample("Pipe Organ", send1=45, a_rel=1.4), sample("Pipe Organ", transpose=-12, volume=-8, keyHi=72, send1=45)], g=CATHEDRAL, tags=["pipe", "big"])
add(C, "Harpsichord", [sample("Harpsichord", send1=18)], g=ROOM, tags=["baroque"])
add(C, "Harpsichord 8 and 4", [sample("Harpsichord"), sample("Harpsichord", transpose=12, volume=-8)], g=ROOM, tags=["baroque", "octave"])
add(C, "Clavisynth", [sample("Clavisynth", *[fx(1, "Phaser", 40, 35, 30, 30)])], g=ROOM, tags=["fm", "clav"])
add(C, "Funky Clav", [pluck(e={"Brightness": 85, "Decay": 22, "Damping": 20, "Pick Pos": 10, "Body": 0, "Pick Hard": 80, "Mute": 95},
                            f_type="HP12", f_cutoff=180, f_env=0, *[fx(1, "Filter", 45, 0, 55, 55)], *[fx(2, "Drive", 20, 30, 65, 30)])], g=ROOM, tags=["clav", "funk"])
add(C, "Accordion", [analog(o1_wave="Pulse", o1_pw=30, o2_wave="Pulse", o2_level=70, o2_fine=12, f_cutoff=2600, f_env=0, a_att=0.05, a_rel=0.12,
                            lfo1_rate=6.5, lfo1_amp=12, voices=16, *[fx(1, "Chorus", 30, 60, 50, 30)])], g=ROOM, tags=["reed"])
add(C, "Toy Organ", [organ("006060000", send1=20, *[fx(1, "Tremolo", 25, 65, 0, 100)])], g=ROOM, tags=["toy"])
add(C, "Synth Organ", [analog(o1_wave="Square", o2_wave="Square", o2_semi=12, o2_level=60, f_cutoff=3500, f_env=0, a_att=0.005, a_rel=0.08, *[ROT_SLOW])], g=ROOM, tags=["synth"])
add(C, "Reed Organ", [organ("006800400", *[fx(1, "Chorus", 25, 20, 50, 30)], a_att=0.04)], g=ROOM, tags=["harmonium"])
add(C, "Theatre Organ", [organ("848838000", *[fx(1, "Tremolo", 30, 60, 0, 100)], send1=40)], g=HALL, tags=["theatre"])
add(C, "Leslie Lead Organ", [organ("888888000", *[ROT_FAST], *[fx(2, "Drive", 65, 25, 55, 60)], polyMode="Mono", glide=60)], g=ROOM, tags=["mono", "lead"])
add(C, "Organ and Choir", [organ("008800000", *[ROT_SLOW]), choir("a", "alto", volume=-10, a_att=0.5)], g=HALL, tags=["layer", "gospel"])

# ================================================================ 4 Strings
C = "Strings"
STR = dict(a_att=0.12, a_rel=0.9, send1=35)
add(C, "Full String Section", [sample("Violin Section", *[STR]), sample("Viola Section", volume=-8, *[STR]), sample("Cello Section", volume=-6, keyHi=67, *[STR])],
    g=HALL, tags=["ensemble", "orchestral"])
add(C, "Violins", [sample("Violin Section", *[STR])], g=HALL, tags=["ensemble"])
add(C, "Violas", [sample("Viola Section", *[STR])], g=HALL, tags=["ensemble"])
add(C, "Cellos", [sample("Cello Section", *[STR])], g=HALL, tags=["ensemble", "low"])
add(C, "Low Strings", [sample("Cello Section", *[STR]), sample("Solo Contrabass", transpose=0, volume=-6, keyHi=60, *[STR])], g=HALL, tags=["low", "cinematic"])
add(C, "Solo Violin", [sample("Solo Violin", a_att=0.08, a_rel=0.6, send1=28)], g=HALL, tags=["solo"])
add(C, "Solo Contrabass", [sample("Solo Contrabass", a_att=0.08, a_rel=0.7, send1=25)], g=HALL, tags=["solo", "low"])
add(C, "Pizzicato Section", [sample("Violin Pizzicato", send1=28), sample("Cello Pizzicato", keyHi=55, send1=28)], g=HALL, tags=["pizzicato"])
add(C, "Spiccato Violins", [sample("Violin Spiccato", send1=25)], g=HALL, tags=["short", "ostinato"])
add(C, "Tremolo Strings", [sample("Violin Tremolo", *[STR]), sample("Cello Section", volume=-12, keyHi=60, *[STR])], g=HALL, tags=["tremolo", "tension"])
add(C, "Slow Swell Strings", [sample("Violin Section", a_att=1.5, a_rel=2.0, send1=45), sample("Cello Section", a_att=1.6, a_rel=2.0, volume=-8, send1=45)],
    g=CATHEDRAL, tags=["swell", "cinematic"])
add(C, "Chamber Strings", [sample("Solo Violin", a_att=0.1, pan=-30, send1=25), sample("Viola Section", volume=-10, pan=10, *[STR]), sample("Solo Contrabass", volume=-8, keyHi=55, pan=25, *[STR])],
    g=ROOM, tags=["chamber", "intimate"])
add(C, "Octave Strings", [sample("Violin Section", *[STR]), sample("Violin Section", transpose=12, volume=-10, *[STR])], g=HALL, tags=["octave", "bright"])
add(C, "Concert Harp", [sample("Concert Harp", a_rel=1.8, send1=35)], g=HALL, tags=["harp"])
add(C, "Harp and Strings", [sample("Concert Harp", send1=30), sample("Violin Section", volume=-12, **o(STR, a_att=0.6))], g=HALL, tags=["layer"])
add(C, "Synth Strings", [analog(o1_wave="Saw", o2_wave="Saw", o2_level=80, o2_fine=8, unison=4, uni_detune=22, f_type="LP12", f_cutoff=3200, f_env=0, a_att=0.35, a_rel=1.2, *[ENSEMBLE])],
    g=HALL, tags=["synth", "vintage"])
add(C, "String Machine", [analog(o1_wave="Saw", o1_oct=0, o2_wave="Saw", o2_semi=12, o2_level=60, f_type="LP12", f_cutoff=2600, f_env=0, a_att=0.2, a_rel=0.9, *[fx(1, "Ensemble", 80, 60, 50, 70)])],
    g=HALL, tags=["synth", "70s"])
add(C, "Hybrid Strings", [sample("Violin Section", *[STR]), analog(o1_wave="Saw", unison=5, uni_detune=15, f_cutoff=2200, a_att=0.4, a_rel=1.2, volume=-14, *[CHORUS])], g=HALL, tags=["hybrid"])
add(C, "Bowed Granular Strings", [gran("Violin Section", e={"Grain Size": 65, "Density": 70, "Spray": 15, "Scan": 55}), sample("Cello Section", volume=-12, *[STR])],
    g=CATHEDRAL, tags=["granular", "texture"])
add(C, "Epic Unison", [sample("Violin Section", *[STR]), sample("Viola Section", volume=-6, *[STR]), sample("Cello Section", transpose=-12, volume=-6, *[STR]),
                       sample("Solo Contrabass", transpose=-12, volume=-8, keyHi=72, *[STR])], g=HALL, tags=["epic", "unison"])

# ================================================================ 5 Pitched Percussion
C = "Pitched Percussion"
add(C, "Concert Marimba", [sample("Marimba", send1=25)], g=HALL, tags=["marimba"])
add(C, "Soft Marimba", [sample("Marimba", e={"Tone": 30}, velAmp=60, send1=30)], g=HALL, tags=["marimba", "soft"])
add(C, "Vibraphone", [sample("Vibraphone", a_rel=1.5, send1=25)], g=ROOM, tags=["vibes"])
add(C, "Vibes Motor", [sample("Vibraphone", a_rel=1.5, send1=25, *[fx(1, "Tremolo", 50, 35, 0, 100)])], g=ROOM, tags=["vibes", "tremolo"])
add(C, "Bowed Vibes", [sample("Vibraphone Bowed", a_att=0.2, a_rel=2.5, send1=45)], g=CATHEDRAL, tags=["vibes", "bowed"])
add(C, "Xylophone", [sample("Xylophone", send1=20)], g=HALL, tags=["xylophone"])
add(C, "Glockenspiel", [sample("Glockenspiel", a_rel=2.0, send1=30)], g=HALL, tags=["glock"])
add(C, "Kalimba", [sample("Kalimba", send1=20)], g=ROOM, tags=["kalimba", "world"])
add(C, "Balafon", [sample("Balafon", send1=18)], g=ROOM, tags=["world"])
add(C, "Modelled Marimba", [mallet("Marimba", e={"Hardness": 55, "Decay": 52})], g=HALL, tags=["modelled"])
add(C, "Modelled Vibes", [mallet("Vibraphone", e={"Hardness": 50, "Decay": 62}, *[fx(1, "Tremolo", 45, 35, 0, 100)])], g=ROOM, tags=["modelled", "vibes"])
add(C, "Steel Pan", [mallet("Steel Pan", e={"Hardness": 60, "Decay": 50, "Damping": 45}, send1=22)], g=ROOM, tags=["caribbean"])
add(C, "Wooden Kalimba", [mallet("Kalimba", e={"Hardness": 65, "Decay": 40, "Noise": 20})], g=ROOM, tags=["modelled"])
add(C, "Marimba and Vibes", [sample("Marimba"), sample("Vibraphone", volume=-8, a_rel=1.2)], g=HALL, tags=["layer"])
add(C, "Mallet Ensemble", [sample("Marimba", pan=-25), sample("Xylophone", transpose=12, volume=-12, pan=25), sample("Glockenspiel", transpose=12, volume=-18)],
    g=HALL, tags=["ensemble", "orchestral"])
add(C, "Hard Mallet Xylo", [sample("Xylophone", e={"Tone": 75}), mallet("Marimba", e={"Hardness": 95, "Decay": 25}, volume=-14)], g=ROOM, tags=["bright"])
add(C, "Dream Marimba", [sample("Marimba", send1=50, send2=35)], g=merge(CATHEDRAL, dict(dly_div="1/8D", dly_fb=45)), tags=["ambient", "delay"])
add(C, "Mbira Pulse", [sample("Kalimba", send2=30, *[fx(1, "Chorus", 30, 30, 50, 25)])], g=merge(ROOM, dict(dly_div="1/8", dly_fb=30)), tags=["world", "delay"])
add(C, "Glass Marimba", [mallet("Glass", e={"Hardness": 70, "Decay": 55}), sample("Marimba", volume=-8)], g=HALL, tags=["hybrid"])
add(C, "Toy Xylophone", [mallet("Glockenspiel", e={"Hardness": 80, "Decay": 25, "Damping": 70}, transpose=12, send1=18)], g=ROOM, tags=["toy"])

# ================================================================ 6 Bells
C = "Bells"
add(C, "Tubular Bells", [sample("Tubular Bells", a_rel=4, send1=40)], g=CATHEDRAL, tags=["orchestral"])
add(C, "Hand Chimes", [sample("Hand Chimes", a_rel=3, send1=35)], g=HALL, tags=["chimes"])
add(C, "Crystal Glasses", [sample("Wine Glasses", a_att=0.15, a_rel=2.5, send1=45)], g=CATHEDRAL, tags=["glass"])
add(C, "Temple Bells", [sample("Hand Bells", a_rel=4, send1=45)], g=CATHEDRAL, tags=["world"])
add(C, "Church Bells", [mallet("Church Bell", e={"Hardness": 80, "Decay": 70}, a_rel=6, send1=45)], g=CATHEDRAL, tags=["church", "modelled"])
add(C, "Carillon", [mallet("Church Bell", e={"Hardness": 75, "Decay": 55}, transpose=12, a_rel=4, send1=40)], g=CATHEDRAL, tags=["carillon"])
add(C, "Tubular Modelled", [mallet("Tubular Bell", e={"Hardness": 70, "Decay": 65}, a_rel=5, send1=40)], g=CATHEDRAL, tags=["modelled"])
add(C, "Music Box", [mallet("Glockenspiel", e={"Hardness": 85, "Decay": 40, "Damping": 60, "Stretch": 56}, transpose=24, a_rel=1.5, send1=30)], g=HALL, tags=["music box"])
add(C, "Celesta", [mallet("Glockenspiel", e={"Hardness": 40, "Decay": 35, "Damping": 70}, transpose=12, send1=30)], g=HALL, tags=["celesta", "orchestral"])
add(C, "FM Bells", [fm(0, 3.5, 35, 1, 0, e={"Mod Decay": 55, "Detune": 25}, a_dec=4, a_sus=0, a_rel=3, send1=40, *[CHORUS])], g=HALL, tags=["fm"])
add(C, "Digital Bell Pad", [fm(2, 3.5, 28, 7, 30, e={"Mod Decay": 70, "Detune": 35}, a_att=0.01, a_dec=6, a_sus=40, a_rel=3, send1=45, *[ENSEMBLE])], g=CATHEDRAL, tags=["fm", "pad"])
add(C, "Glass Bells", [mallet("Glass", e={"Hardness": 80, "Decay": 65}, a_rel=4, send1=40, *[CHORUS])], g=CATHEDRAL, tags=["glass", "modelled"])
add(C, "Granular Bells", [gran("Glass", e={"Grain Size": 40, "Density": 55, "Pitch Spray": 8}, a_att=0.05), mallet("Vibraphone", volume=-10, a_rel=3)], g=CATHEDRAL, tags=["granular"])
add(C, "Chimes and Glock", [sample("Hand Chimes", a_rel=3), sample("Glockenspiel", transpose=12, volume=-10, a_rel=2)], g=HALL, tags=["layer"])
add(C, "Cathedral Bell Choir", [sample("Tubular Bells", a_rel=4, send1=45), choir("o", "alto", volume=-14, a_att=1.0)], g=CATHEDRAL, tags=["layer", "sacred"])
add(C, "Bell Tree Shimmer", [mallet("Glockenspiel", e={"Hardness": 90, "Decay": 70, "Spread": 90}, transpose=24, a_rel=3, send1=50, send2=30)],
    g=merge(CATHEDRAL, dict(dly_div="1/16", dly_fb=55)), tags=["shimmer"])
add(C, "Gamelan", [mallet("Steel Pan", e={"Stretch": 70, "Hardness": 70, "Decay": 60}), mallet("Kalimba", e={"Stretch": 64}, transpose=12, volume=-10)], g=HALL, tags=["world"])
add(C, "Small Bells", [mallet("Tubular Bell", e={"Hardness": 85, "Decay": 40}, transpose=24, send1=30)], g=HALL, tags=["small"])
add(C, "Dark Bell", [mallet("Church Bell", e={"Hardness": 40, "Decay": 75, "Damping": 70}, transpose=-12, a_rel=6, send1=55)], g=CATHEDRAL, tags=["dark", "cinematic"])
add(C, "Bell Pad", [sample("Tubular Bells", a_rel=4), analog(o1_wave="Triangle", unison=4, a_att=1.2, a_rel=3, f_cutoff=1800, volume=-14, *[CHORUS])], g=CATHEDRAL, tags=["pad", "layer"])


# ================================================================ 7-10 Pads
def warm_pad(*ds, **kv):
    base = dict(o1_wave="Saw", o2_wave="Saw", o2_level=70, o2_fine=7, unison=4, uni_detune=20, f_type="LP24", f_cutoff=1300,
                f_res=12, f_env=15, fe_att=1.0, fe_dec=2.0, fe_sus=40, a_att=0.9, a_dec=2, a_sus=90, a_rel=2.2, send1=40, voices=16)
    apply_dicts(base, ds, kv)
    return analog(**base)


C = "Pads Slow"
add(C, "Slow Rise", [warm_pad(a_att=3.0, fe_att=3.5, f_env=35)], g=HALL, tags=["swell"])
add(C, "Glacier", [gran("Glass", e={"Grain Size": 75, "Density": 60, "Spray": 25, "Pitch Spray": 6}, a_att=2.5, a_rel=4)], g=CATHEDRAL, tags=["granular", "cold"])
add(C, "Long Strings Pad", [sample("Violin Section", a_att=2.5, a_rel=3, send1=50), sample("Cello Section", a_att=2.8, a_rel=3, volume=-8, send1=50)], g=CATHEDRAL, tags=["strings"])
add(C, "Choir Swell", [choir("a", "alto", a_att=2.5, a_rel=3, e={"Singers": 100}), choir("o", "bass", a_att=3, a_rel=3, volume=-6, transpose=-12)], g=CATHEDRAL, tags=["choir"])
add(C, "Evening Pad", [warm_pad(a_att=2.0, f_cutoff=900, *[CHORUS])], g=HALL, tags=["warm", "dark"])
add(C, "Breath Pad", [gran("Breath Choir", e={"Grain Size": 70, "Density": 55}, a_att=2.0, a_rel=3.5), analog(o1_wave="Sine", a_att=2.5, a_rel=3, volume=-14)], g=CATHEDRAL, tags=["breath"])
add(C, "Orchestral Swell", [sample("Violin Section", a_att=2, a_rel=2.5, send1=45), sample("French Horn", a_att=2.2, a_rel=2.5, volume=-8, keyHi=72, send1=45)], g=CATHEDRAL, tags=["orchestral"])
add(C, "Slow Organ Pad", [organ("008808000", a_att=1.8, a_rel=2.5, send1=45, *[ROT_SLOW])], g=CATHEDRAL, tags=["organ"])
add(C, "Bowed Air", [gran("Bowed", e={"Grain Size": 80, "Density": 65, "Spray": 12}, a_att=2.2, a_rel=3)], g=CATHEDRAL, tags=["granular", "strings"])
add(C, "Dawn", [warm_pad(a_att=4, f_cutoff=700, f_env=55, fe_att=5, fe_dec=5, fe_sus=60), mallet("Vibraphone", volume=-16, transpose=12, a_rel=3, send1=60)], g=CATHEDRAL, tags=["evolving"])
add(C, "Cinematic Bed", [warm_pad(transpose=-12, a_att=2.5, f_cutoff=700), gran("Air", a_att=3, volume=-10)], g=CATHEDRAL, tags=["cinematic", "dark"])
add(C, "Soft Brass Pad", [sample("French Horn", a_att=1.5, a_rel=2.2, send1=45), sample("Trombone", a_att=1.6, a_rel=2.2, volume=-8, send1=45)], g=CATHEDRAL, tags=["brass"])
add(C, "Woodwind Pad", [sample("Flute", a_att=1.2, a_rel=2, send1=45), sample("Clarinet", a_att=1.3, a_rel=2, volume=-6, transpose=-12, send1=45)], g=HALL, tags=["woodwind"])
add(C, "Haze", [warm_pad(a_att=2.5, *[fx(1, "Chorus", 70, 15, 50, 60)], *[fx(2, "Bitcrush", 15, 5, 30, 25)], f_cutoff=1100)], g=CATHEDRAL, tags=["lofi"])
add(C, "Ethereal Voices", [choir("u", "soprano", a_att=2.0, a_rel=3, e={"Breath": 40, "Vowel Move": 40}), gran("Breath Choir", a_att=2.5, volume=-10)], g=CATHEDRAL, tags=["choir", "airy"])
add(C, "Slow Sine Stack", [analog(o1_wave="Sine", o2_wave="Sine", o2_semi=12, o2_level=40, unison=3, uni_detune=10, f_type="Off", a_att=2.5, a_rel=3, send1=50)], g=CATHEDRAL, tags=["pure"])
add(C, "Deep Space", [warm_pad(a_att=3, f_cutoff=500, f_res=30, transpose=-12, send1=60), gran("Metal", a_att=4, volume=-16, e={"Grain Size": 85})], g=CATHEDRAL, tags=["dark", "space"])
add(C, "Pipe Swell", [sample("Pipe Organ Soft", a_att=2.0, a_rel=2.5, send1=50)], g=CATHEDRAL, tags=["organ"])
add(C, "Piano Freeze", [gran("Kawai Grand", e={"Grain Size": 80, "Density": 70, "Spray": 8, "Position": 15}, a_att=1.8, a_rel=3)], g=CATHEDRAL, tags=["granular", "piano"])
add(C, "Analog Strings Slow", [warm_pad(o1_wave="Saw", o2_level=0, unison=6, uni_detune=25, f_type="LP12", f_cutoff=2200, f_env=0, a_att=2.0, *[ENSEMBLE])], g=HALL, tags=["vintage"])

C = "Pads Bright"
BR = dict(f_cutoff=4500, f_res=10, f_env=10, a_att=0.25, a_rel=1.6)
add(C, "Supersaw Pad", [warm_pad(unison=7, uni_detune=35, *[BR])], g=HALL, tags=["supersaw", "trance"])
add(C, "Crystal Pad", [warm_pad(*[BR]), mallet("Glass", transpose=12, volume=-14, a_rel=2.5)], g=HALL, tags=["sparkle"])
add(C, "Glass Choir", [choir("i", "soprano", e={"Brightness": 80}, a_att=0.4), gran("Glass", volume=-10, a_att=0.6)], g=CATHEDRAL, tags=["choir", "bright"])
add(C, "Shimmer", [warm_pad(*[BR], send1=55, send2=40), warm_pad(transpose=12, volume=-12, *[BR])], g=merge(CATHEDRAL, dict(dly_div="1/8D", dly_fb=55)), tags=["shimmer"])
add(C, "Bright Strings", [sample("Violin Section", e={"Tone": 70}, a_att=0.3, a_rel=1.5, send1=40), sample("Violin Section", transpose=12, volume=-12, a_att=0.3, send1=40)], g=HALL, tags=["strings"])
add(C, "Hoover Pad", [analog(o1_wave="Pulse", o1_pw=25, o2_wave="Saw", o2_level=80, o2_fine=15, unison=7, uni_detune=40, f_cutoff=3500, a_att=0.2, a_rel=1.2, lfo1_pw=40, lfo1_rate=0.6, *[ENSEMBLE])],
    g=HALL, tags=["rave"])
add(C, "Sunbeam", [warm_pad(o1_wave="Square", o2_wave="Saw", *[BR], *[CHORUS]), analog(o1_wave="Sine", transpose=12, a_att=0.3, a_rel=1.6, volume=-14)], g=HALL, tags=["warm-bright"])
add(C, "Polysynth Brass Pad", [analog(o1_wave="Saw", o2_wave="Saw", o2_fine=10, o2_level=90, f_cutoff=1800, f_env=45, fe_att=0.15, fe_dec=0.8, fe_sus=50, a_att=0.12, a_rel=1.0, unison=2, *[CHORUS])],
    g=HALL, tags=["80s"])
add(C, "Air Pad", [gran("Air", e={"Grain Size": 60, "Density": 80}, a_att=0.5), warm_pad(f_type="HP12", f_cutoff=600, f_env=0, a_att=0.6, volume=-10)],
    g=CATHEDRAL, tags=["airy"])
add(C, "Digital Pad", [fm(1, 2, 25, 3, 18, e={"Mod Decay": 100, "Detune": 40}, a_att=0.4, a_rel=1.8, send1=40, *[ENSEMBLE])], g=HALL, tags=["fm"])
add(C, "Silver Pad", [warm_pad(o1_wave="Pulse", o1_pw=40, lfo1_pw=30, lfo1_rate=0.4, *[BR]), gran("Glass", volume=-12, a_att=0.5)], g=HALL, tags=["pwm"])
add(C, "Bright Organ Pad", [organ("808808008", a_att=0.6, a_rel=1.5, send1=40, *[fx(1, "Chorus", 50, 20, 50, 40)])], g=HALL, tags=["organ"])
add(C, "Bell Synth Pad", [warm_pad(*[BR]), fm(0, 3.5, 25, 1, 0, a_dec=3, a_sus=0, volume=-12, transpose=12)], g=HALL, tags=["bell"])
add(C, "Euphoria", [warm_pad(unison=7, uni_detune=30, f_cutoff=3000, a_att=0.4, send1=50, send2=25), warm_pad(transpose=-12, unison=3, f_cutoff=2000, volume=-8)],
    g=merge(HALL, dict(dly_div="1/4D", dly_fb=35)), tags=["trance", "big"])
add(C, "Heaven Choir", [choir("a", "soprano", e={"Singers": 100, "Brightness": 75}, a_att=0.5, send1=50), choir("o", "tenor", volume=-6, a_att=0.6, send1=50)], g=CATHEDRAL, tags=["choir"])
add(C, "Spectral Pad", [gran("Metal", e={"Grain Size": 50, "Density": 70, "Pitch Spray": 4}, a_att=0.4), warm_pad(*[BR], volume=-8)], g=CATHEDRAL, tags=["metallic"])
add(C, "Light Strings Synth", [analog(o1_wave="Saw", o2_wave="Saw", o2_semi=12, o2_level=50, f_type="LP12", f_cutoff=5000, f_env=0, a_att=0.3, a_rel=1.2, *[fx(1, "Ensemble", 70, 50, 50, 60)])], g=HALL, tags=["string machine"])
add(C, "Pop Pad", [warm_pad(*[BR], *[CHORUS])], g=HALL, tags=["pop"])
add(C, "Wide Unison", [warm_pad(unison=7, uni_detune=28, uni_spread=100, *[BR])], g=HALL, tags=["wide"])
add(C, "Halo", [warm_pad(*[BR], send1=60), choir("e", "soprano", transpose=12, volume=-14, a_att=0.5)], g=CATHEDRAL, tags=["angelic"])

C = "Pads Warm"
W = dict(f_cutoff=900, f_res=15, a_att=0.6, a_rel=1.8)
add(C, "Warm Blanket", [warm_pad(*[W])], g=HALL, tags=["classic"])
add(C, "Analog Warmth", [warm_pad(o1_wave="Saw", o2_wave="Square", *[W], *[CHORUS], drift=40)], g=HALL, tags=["analog"])
add(C, "Velvet Strings", [sample("Viola Section", e={"Tone": 30}, a_att=0.5, a_rel=1.8, send1=40), sample("Cello Section", e={"Tone": 30}, volume=-6, a_att=0.5, send1=40)], g=HALL, tags=["strings"])
add(C, "Mellow Brass Pad", [sample("French Horn", e={"Tone": 30}, a_att=0.6, a_rel=1.6, send1=40), warm_pad(*[W], volume=-12)], g=HALL, tags=["horns"])
add(C, "Soft Choir Pad", [choir("o", "alto", e={"Brightness": 30}, a_att=0.6), choir("u", "bass", transpose=-12, volume=-6, a_att=0.7)], g=HALL, tags=["choir"])
add(C, "Tape Pad", [warm_pad(*[W], *[fx(1, "Chorus", 60, 10, 50, 55)], lfo1_pitch=6, lfo1_rate=0.7)], g=HALL, tags=["tape", "wobble"])
add(C, "Wool", [warm_pad(o1_wave="Triangle", o2_wave="Triangle", f_type="LP12", f_cutoff=1600, **{k: v for k, v in W.items() if k != "f_cutoff"})], g=HALL, tags=["soft"])
add(C, "Organ Warmth", [organ("808400000", a_att=0.5, a_rel=1.5, send1=40, *[ROT_SLOW])], g=HALL, tags=["organ"])
add(C, "Woodwind Warmth", [sample("Clarinet", a_att=0.5, a_rel=1.5, send1=40), sample("Bassoon", transpose=0, volume=-6, keyHi=60, a_att=0.5, send1=40)], g=HALL, tags=["woodwind"])
add(C, "Amber", [warm_pad(*[W]), sample("Rhodes Mk", volume=-12, e={"Tone": 30})], g=HALL, tags=["keys", "layer"])
add(C, "Low Glow", [warm_pad(transpose=-12, f_cutoff=600, a_att=0.7, a_rel=2), analog(o1_wave="Sine", a_att=0.8, a_rel=2, volume=-10)], g=HALL, tags=["dark"])
add(C, "Hug", [warm_pad(*[W], unison=6, uni_detune=18, *[ENSEMBLE])], g=HALL, tags=["wide"])
add(C, "Cello Pad", [gran("Cello Section", e={"Grain Size": 75, "Density": 65, "Spray": 10}, a_att=0.8), sample("Cello Section", volume=-8, a_att=0.6, send1=40)], g=HALL, tags=["granular"])
add(C, "Felt Pad", [sample("Yamaha Upright", e={"Tone": 15}, f_type="LP12", f_cutoff=1200, f_env=0, a_rel=2), warm_pad(*[W], volume=-8)], g=HALL, tags=["piano", "layer"])
add(C, "Sunset", [warm_pad(*[W], f_env=30, fe_att=2, fe_dec=4, fe_sus=30), mallet("Vibraphone", volume=-16, e={"Hardness": 30}, a_rel=2.5)], g=HALL, tags=["evolving"])
add(C, "Mellotron Style", [sample("Violin Section", e={"Tone": 35}, f_type="LP12", f_cutoff=3500, f_env=0, a_att=0.15, a_rel=0.6, lfo1_pitch=5, lfo1_rate=0.8, *[fx(1, "Chorus", 40, 8, 50, 40)])],
    g=ROOM, tags=["vintage", "tape"])
add(C, "Hymn", [organ("008800000", a_att=0.5, a_rel=1.5, send1=45), choir("o", "tenor", volume=-8)], g=CATHEDRAL, tags=["sacred"])
add(C, "Fireplace", [warm_pad(*[W], drift=60, *[fx(1, "Drive", 20, 30, 40, 35)])], g=ROOM, tags=["saturated"])
add(C, "Honey", [warm_pad(o1_wave="Square", f_cutoff=1200, a_att=0.5, a_rel=1.6, f_res=25), analog(o1_wave="Saw", transpose=12, f_cutoff=1500, a_att=0.6, a_rel=1.6, volume=-14)], g=HALL, tags=["sweet"])
add(C, "Cozy Strings Synth", [analog(o1_wave="Saw", unison=5, uni_detune=18, f_type="LP12", f_cutoff=1700, f_env=0, a_att=0.6, a_rel=1.8, *[ENSEMBLE])], g=HALL, tags=["string machine"])

C = "Pads Moving"
add(C, "Filter Sweep Pad", [warm_pad(f_cutoff=800, f_res=35, lfo1_rate=0.15, lfo1_cutoff=45)], g=HALL, tags=["sweep"])
add(C, "Phase Drift", [warm_pad(f_cutoff=1500, *[fx(1, "Phaser", 75, 10, 60, 60)])], g=HALL, tags=["phaser"])
add(C, "Pulsing Pad", [warm_pad(f_cutoff=2000, a_att=0.3, *[fx(1, "Tremolo", 80, 50, 60, 100)])], g=HALL, tags=["rhythmic"])
add(C, "Grain Storm", [gran("Breath Choir", e={"Grain Size": 25, "Density": 85, "Spray": 45, "Pitch Spray": 15, "Scan": 70}, a_att=0.4)], g=CATHEDRAL, tags=["granular"])
add(C, "Scanning Strings", [gran("Bowed", e={"Scan": 80, "Grain Size": 50, "Density": 70}, a_att=0.5), warm_pad(volume=-10, f_cutoff=1200)], g=CATHEDRAL, tags=["granular"])
add(C, "Wandering Vowels", [choir("a", "alto", e={"Vowel Move": 100, "Singers": 80}, a_att=0.6, lfo2_dest="Engine 1", lfo2_rate=0.12, lfo2_amount=70)], g=CATHEDRAL, tags=["choir", "morph"])
add(C, "Stereo Rotation", [warm_pad(lfo2_dest="Pan", lfo2_rate=0.25, lfo2_amount=80, f_cutoff=1600), warm_pad(transpose=12, lfo2_dest="Pan", lfo2_rate=0.33, lfo2_amount=-80, volume=-8)],
    g=HALL, tags=["stereo", "motion"])
add(C, "PWM Choir", [analog(o1_wave="Pulse", o2_wave="Pulse", o2_level=80, o2_fine=6, lfo1_pw=70, lfo1_rate=0.5, f_cutoff=2400, a_att=0.5, a_rel=1.8, unison=3, *[CHORUS])], g=HALL, tags=["pwm"])
add(C, "Gated Pad", [warm_pad(f_cutoff=2500, a_att=0.05, *[fx(1, "Tremolo", 100, 60, 100, 100)], send2=30)], g=merge(HALL, dict(dly_div="1/8", dly_fb=25)), tags=["gated", "trance"])
add(C, "Breathing Pad", [warm_pad(f_cutoff=1000, lfo2_dest="Amp", lfo2_rate=0.2, lfo2_amount=60, lfo1_cutoff=30, lfo1_rate=0.2)], g=HALL, tags=["breathing"])
add(C, "Sample and Hold Pad", [warm_pad(f_cutoff=1200, f_res=40, lfo2_shape="S&H", lfo2_dest="Cutoff", lfo2_rate=6, lfo2_amount=35)], g=HALL, tags=["random"])
add(C, "Metal Drift", [gran("Metal", e={"Scan": 65, "Grain Size": 45, "Density": 60, "Spread": 90}, a_att=0.6), warm_pad(volume=-12, f_cutoff=900)], g=CATHEDRAL, tags=["metallic"])
add(C, "Flanged Strings", [sample("Violin Section", a_att=0.4, a_rel=1.5, send1=40, *[fx(1, "Flanger", 60, 15, 70, 50)])], g=HALL, tags=["flanger"])
add(C, "Auto Pan Keys Pad", [sample("Rhodes Mk", a_att=0.3, a_rel=2, *[fx(1, "Auto-Pan", 85, 30, 0, 100)], *[fx(2, "Chorus", 50, 20, 50, 40)]), warm_pad(volume=-12)], g=HALL, tags=["keys"])
add(C, "Pulse Sweep Texture", [gran("Pulse Sweep", e={"Scan": 75, "Density": 70, "Grain Size": 55}, a_att=0.4)], g=HALL, tags=["granular"])
add(C, "Wavering Organ", [organ("888808000", a_att=0.5, a_rel=1.5, *[fx(1, "Rotary", 50, 50, 60, 100)], lfo2_dest="Cutoff", f_type="LP12", f_cutoff=3000, lfo2_rate=0.1, lfo2_amount=40)],
    g=HALL, tags=["organ"])
add(C, "Tidal", [warm_pad(f_cutoff=700, f_res=25, lfo1_cutoff=60, lfo1_rate=0.08, lfo1_shape="Triangle", send1=55)], g=CATHEDRAL, tags=["slow motion"])
add(C, "Shifting Formants", [analog(o1_wave="Saw", unison=4, f_type="BP12", f_cutoff=900, f_res=55, lfo2_dest="Cutoff", lfo2_rate=0.3, lfo2_amount=45, a_att=0.5, a_rel=1.6, *[CHORUS])],
    g=HALL, tags=["vocal", "filter"])
add(C, "Bitcrushed Motion", [warm_pad(f_cutoff=2000, *[fx(1, "Bitcrush", 40, 30, 50, 35)], lfo2_dest="Engine 1", lfo2_amount=0, lfo1_cutoff=35, lfo1_rate=0.3)], g=HALL, tags=["lofi"])
add(C, "Orbit", [gran("Glass", e={"Scan": 85, "Spread": 100, "Density": 60}, a_att=0.5, lfo2_dest="Pan", lfo2_rate=0.15, lfo2_amount=60), choir("u", "alto", volume=-12)], g=CATHEDRAL, tags=["space"])

# ================================================================ 11 Plucks
C = "Plucks"
add(C, "Analog Pluck", [analog(o1_wave="Saw", f_cutoff=400, f_res=25, f_env=60, fe_dec=0.25, fe_sus=0, a_dec=0.5, a_sus=0, a_rel=0.3, send1=25)], g=ROOM, tags=["synth"])
add(C, "Square Pluck", [analog(o1_wave="Square", f_cutoff=600, f_env=55, fe_dec=0.2, fe_sus=0, a_dec=0.4, a_sus=0, a_rel=0.25, send2=25)], g=merge(ROOM, dict(dly_div="1/8D")), tags=["synth", "delay"])
add(C, "Nylon Pluck", [pluck(e={"Brightness": 45, "Decay": 55, "Damping": 55, "Body": 70, "Pick Hard": 30})], g=ROOM, tags=["modelled", "nylon"])
add(C, "Steel Pluck", [pluck(e={"Brightness": 72, "Decay": 60, "Damping": 35, "Body": 55, "Pick Hard": 60, "Detune": 25})], g=ROOM, tags=["modelled", "steel"])
add(C, "Harp Pluck", [sample("Concert Harp", send1=30)], g=HALL, tags=["harp"])
add(C, "Pizz Pluck", [sample("Violin Pizzicato", send1=25)], g=HALL, tags=["pizzicato"])
add(C, "Kalimba Pluck", [sample("Kalimba"), pluck(e={"Brightness": 60, "Decay": 35, "Body": 20}, transpose=12, volume=-14)], g=ROOM, tags=["kalimba"])
add(C, "FM Pluck", [fm(0, 2, 40, 1, 0, e={"Mod Decay": 15}, a_dec=0.6, a_sus=0, a_rel=0.3, send2=20)], g=merge(ROOM, dict(dly_div="1/8")), tags=["fm"])
add(C, "Bell Pluck", [fm(0, 3.5, 30, 1, 0, e={"Mod Decay": 20}, a_dec=1.0, a_sus=0, a_rel=0.5), analog(o1_wave="Saw", f_cutoff=500, f_env=50, fe_dec=0.2, fe_sus=0, a_dec=0.4, a_sus=0, volume=-10)],
    g=ROOM, tags=["bell"])
add(C, "Supersaw Pluck", [analog(o1_wave="Saw", unison=7, uni_detune=30, f_cutoff=500, f_env=70, fe_dec=0.3, fe_sus=0, a_dec=0.6, a_sus=0, a_rel=0.4, send2=30)],
    g=merge(HALL, dict(dly_div="1/8D", dly_fb=40)), tags=["trance"])
add(C, "Marimba Pluck", [mallet("Marimba", e={"Hardness": 70, "Decay": 35}), analog(o1_wave="Square", f_cutoff=800, f_env=40, fe_dec=0.15, fe_sus=0, a_dec=0.3, a_sus=0, volume=-12)], g=ROOM, tags=["hybrid"])
add(C, "Koto Style", [pluck(e={"Brightness": 80, "Decay": 50, "Damping": 30, "Pick Pos": 8, "Body": 25, "Pick Hard": 75})], g=ROOM, tags=["world"])
add(C, "Muted Pluck", [pluck(e={"Brightness": 40, "Decay": 15, "Damping": 75, "Body": 50, "Mute": 100})], g=ROOM, tags=["muted"])
add(C, "Glass Pluck", [mallet("Glass", e={"Hardness": 85, "Decay": 30}), pluck(e={"Brightness": 85, "Decay": 25}, volume=-10)], g=HALL, tags=["glassy"])
add(C, "Harp and Bells", [sample("Concert Harp"), mallet("Glockenspiel", transpose=12, volume=-16, e={"Decay": 40})], g=HALL, tags=["layer"])
add(C, "Banjo Style", [pluck(e={"Brightness": 90, "Decay": 35, "Damping": 15, "Pick Pos": 6, "Body": 80, "Pick Hard": 90})], g=ROOM, tags=["bright"])
add(C, "Echo Pluck", [pluck(e={"Brightness": 65, "Decay": 45}, send2=45)], g=merge(HALL, dict(dly_div="1/8D", dly_fb=55)), tags=["delay"])
add(C, "Synth Harp", [analog(o1_wave="Triangle", o2_wave="Saw", o2_level=40, f_cutoff=1500, f_env=40, fe_dec=0.6, fe_sus=10, a_dec=1.5, a_sus=0, a_rel=1.0, send1=40, *[CHORUS])], g=HALL, tags=["synth"])
add(C, "Dulcimer Style", [pluck(e={"Brightness": 70, "Decay": 65, "Detune": 60, "Body": 40, "Pick Hard": 85}), pluck(transpose=12, volume=-12, e={"Brightness": 70, "Decay": 55})], g=ROOM, tags=["hammered"])
add(C, "Lo-Fi Pluck", [pluck(e={"Brightness": 40, "Decay": 40}, *[fx(1, "Bitcrush", 35, 25, 30, 45)], *[fx(2, "Chorus", 50, 15, 50, 40)])], g=ROOM, tags=["lofi"])


# ================================================================ 12-14 Synth basses
def bass(*ds, **kv):
    base = dict(polyMode="Mono", voices=1, glide=0, o1_wave="Saw", f_cutoff=600, f_res=20, f_env=40, fe_dec=0.3, fe_sus=20,
                a_att=0.002, a_dec=0.5, a_sus=90, a_rel=0.12, send1=0, velAmp=40)
    apply_dicts(base, ds, kv)
    return analog(**base)


C = "Synth-Bass Sub"
SUB = dict(o1_wave="Sine", f_type="Off", f_env=0)
add(C, "Pure Sub", [bass(*[SUB])], tags=["sine"])
add(C, "Sub Triangle", [bass(o1_wave="Triangle", f_type="Off", f_env=0)], tags=["triangle"])
add(C, "Sub with Click", [bass(*[SUB]), analog(o1_wave="Square", f_cutoff=3000, a_dec=0.02, a_sus=0, a_rel=0.02, volume=-14, polyMode="Mono", voices=1)], tags=["click"])
add(C, "808 Style", [bass(*[SUB], a_dec=1.8, a_sus=0, a_rel=0.3, glide=0, lfo1_pitch=0, *[fx(2, "Drive", 25, 0, 70, 30)])], tags=["808", "trap"])
add(C, "808 Glide", [bass(*[SUB], a_dec=2.0, a_sus=0, polyMode="Legato", glide=90, *[fx(2, "Drive", 35, 0, 70, 35)])], tags=["808", "glide"])
add(C, "Round Sub", [bass(o1_wave="Sine", o2_wave="Sine", o2_semi=12, o2_level=25, f_type="Off", f_env=0)], tags=["round"])
add(C, "Deep House Sub", [bass(o1_wave="Square", f_cutoff=250, f_res=10, f_env=20, a_dec=0.4, a_sus=50)], tags=["house"])
add(C, "Sub Pulse", [bass(o1_wave="Pulse", o1_pw=15, f_cutoff=180, f_res=5, f_env=10)], tags=["pulse"])
add(C, "Dub Sub", [bass(*[SUB], a_rel=0.3, *[fx(1, "Filter", 30, 0, 30, 0)])], tags=["dub", "reggae"])
add(C, "Felt Sub", [bass(o1_wave="Triangle", f_type="LP12", f_cutoff=200, f_env=0, a_att=0.01)], tags=["soft"])
add(C, "Sub Octaves", [bass(*[SUB]), bass(o1_wave="Triangle", transpose=12, f_type="Off", f_env=0, volume=-12)], tags=["octave"])
add(C, "Saturated Sub", [bass(*[SUB], *[fx(1, "Drive", 45, 10, 60, 50)])], tags=["harmonics"])
add(C, "Sub Kick Bass", [bass(*[SUB], a_dec=0.6, a_sus=40, lfo2_dest="Pitch", lfo2_shape="Saw Down", lfo2_rate=8, lfo2_amount=0)], tags=["punchy"])
add(C, "Garage Sub", [bass(o1_wave="Sine", sub_level=40, f_type="Off", f_env=0, polyMode="Legato", glide=40)], tags=["garage"])
add(C, "Trap Sub Long", [bass(*[SUB], a_dec=4, a_sus=0, a_rel=0.5, *[fx(2, "Drive", 30, 0, 80, 30)])], tags=["trap"])
add(C, "Wobble Sub", [bass(o1_wave="Saw", f_cutoff=200, f_res=30, f_env=0, lfo1_cutoff=55, lfo1_rate=3.0, lfo1_delay=0)], tags=["wobble", "dubstep"])
add(C, "Sine Plus Fifth", [bass(*[SUB]), analog(o1_wave="Sine", transpose=19, a_att=0.01, a_rel=0.1, volume=-22, polyMode="Mono", voices=1)], tags=["harmonic"])
add(C, "Analog Sub", [bass(o1_wave="Square", f_cutoff=150, f_res=0, f_env=5, drift=40)], tags=["analog"])
add(C, "Sub Pluck", [bass(*[SUB], a_dec=0.35, a_sus=0, a_rel=0.15)], tags=["short"])
add(C, "Mega Sub", [bass(*[SUB], unison=2, uni_detune=4, *[fx(1, "Compressor", 60, 40, 60, 100)])], tags=["loud"])

C = "Synth-Bass Drone"
DR = dict(a_att=0.8, a_rel=2.5, a_sus=100, polyMode="Poly", voices=8, send1=40)
add(C, "Dark Drone", [bass(o1_wave="Saw", o2_wave="Saw", o2_level=80, o2_fine=7, unison=3, f_cutoff=300, f_res=30, lfo1_cutoff=25, lfo1_rate=0.1, *[DR])], g=CATHEDRAL, tags=["dark"])
add(C, "Earth Hum", [bass(o1_wave="Sine", o2_wave="Triangle", o2_semi=7, o2_level=30, f_type="Off", f_env=0, *[DR])], g=CATHEDRAL, tags=["fifth"])
add(C, "Granular Rumble", [gran("Bowed", e={"Grain Size": 80, "Density": 70, "Spray": 20}, transpose=-12, a_att=1.5, a_rel=3), bass(o1_wave="Sine", f_type="Off", *[DR], volume=-8)],
    g=CATHEDRAL, tags=["granular"])
add(C, "Cello Drone", [sample("Cello Section", transpose=-12, a_att=1.2, a_rel=2.5, send1=45), sample("Solo Contrabass", a_att=1.5, a_rel=2.5, volume=-6, send1=45)], g=CATHEDRAL, tags=["strings"])
add(C, "Organ Drone", [organ("880000000", a_att=1.0, a_rel=2, send1=45, *[ROT_SLOW])], g=CATHEDRAL, tags=["organ"])
add(C, "Monk Drone", [choir("o", "bass", e={"Singers": 100, "Brightness": 20}, transpose=-12, a_att=1.5, a_rel=3)], g=CATHEDRAL, tags=["chant"])
add(C, "Metal Drone", [gran("Metal", transpose=-24, e={"Grain Size": 90, "Density": 70}, a_att=2, a_rel=3), bass(o1_wave="Sine", f_type="Off", *[DR], volume=-10)], g=CATHEDRAL, tags=["industrial"])
add(C, "Didgeridoo Style", [bass(o1_wave="Saw", f_type="BP12", f_cutoff=400, f_res=60, lfo2_dest="Cutoff", lfo2_rate=2.5, lfo2_amount=35, lfo2_shape="Triangle", *[DR])], g=HALL, tags=["world"])
add(C, "Tanpura Style", [pluck(e={"Brightness": 70, "Decay": 95, "Damping": 15, "Detune": 40, "Body": 40}, a_rel=3, send1=45),
                         pluck(transpose=7, volume=-8, e={"Decay": 95, "Detune": 40}, a_rel=3, send1=45)], g=CATHEDRAL, tags=["indian", "drone"])
add(C, "Bagpipe Style", [bass(o1_wave="Pulse", o1_pw=30, o2_wave="Saw", o2_semi=12, o2_level=40, f_cutoff=1800, f_env=0, *[DR])], g=HALL, tags=["reed"])
add(C, "Space Rumble", [bass(o1_wave="Saw", f_type="LP12", f_cutoff=150, f_res=45, lfo2_shape="S&H", lfo2_dest="Cutoff", lfo2_rate=1.5, lfo2_amount=25, *[DR])], g=CATHEDRAL, tags=["sci-fi"])
add(C, "Swelling Fifths", [bass(o1_wave="Saw", o2_wave="Saw", o2_semi=7, o2_level=70, f_cutoff=400, f_env=30, fe_att=3, fe_dec=3, *[DR])], g=CATHEDRAL, tags=["power"])
add(C, "Tape Drone", [bass(o1_wave="Triangle", unison=3, uni_detune=12, f_type="LP12", f_cutoff=600, lfo1_pitch=8, lfo1_rate=0.3, *[fx(1, "Chorus", 50, 10, 50, 50)], *[DR])], g=CATHEDRAL, tags=["tape"])
add(C, "Pipe Drone", [sample("Pipe Organ", transpose=-12, a_att=1.0, a_rel=2.5, send1=50)], g=CATHEDRAL, tags=["pipe"])
add(C, "Bowed Bass Drone", [sample("Solo Contrabass", a_att=1, a_rel=2, send1=40, *[fx(1, "Chorus", 30, 10, 50, 25)])], g=CATHEDRAL, tags=["bowed"])
add(C, "Throat Drone", [choir("a", "bass", e={"Vowel Move": 60, "Singers": 40, "Breath": 30}, transpose=-12, a_att=1.2, a_rel=3)], g=CATHEDRAL, tags=["vocal"])
add(C, "Moving Low Pad", [bass(o1_wave="Saw", unison=5, uni_detune=20, f_cutoff=350, lfo1_cutoff=40, lfo1_rate=0.12, *[DR], *[fx(1, "Phaser", 60, 10, 50, 40)])], g=CATHEDRAL, tags=["motion"])
add(C, "Engine Room", [bass(o1_wave="Square", f_cutoff=250, f_res=35, *[DR], *[fx(1, "Tremolo", 50, 55, 60, 100)], *[fx(2, "Drive", 40, 20, 40, 45)])], g=HALL, tags=["mechanical"])
add(C, "Dark Matter", [gran("Air", transpose=-24, a_att=2, a_rel=3), bass(o1_wave="Saw", f_cutoff=200, f_res=40, *[DR], volume=-6)], g=CATHEDRAL, tags=["dark"])
add(C, "Deep Horns Drone", [sample("Tuba", a_att=1.2, a_rel=2.5, send1=45), sample("Trombone", transpose=-12, a_att=1.3, a_rel=2.5, volume=-6, send1=45)], g=CATHEDRAL, tags=["brass"])

C = "Synth-Bass"
add(C, "Classic Moog Style", [bass(o1_wave="Saw", o2_wave="Saw", o2_level=70, o2_fine=-6, f_cutoff=500, f_res=30, f_env=45, fe_dec=0.35, f_drive=30)], tags=["ladder", "classic"])
add(C, "Acid Line", [bass(o1_wave="Saw", f_cutoff=300, f_res=80, f_env=65, fe_dec=0.18, fe_sus=0, polyMode="Legato", glide=60, *[fx(2, "Drive", 45, 20, 60, 50)])], tags=["acid", "303"])
add(C, "Square Acid", [bass(o1_wave="Square", f_cutoff=350, f_res=75, f_env=60, fe_dec=0.2, fe_sus=0, polyMode="Legato", glide=60, *[fx(2, "Drive", 35, 20, 60, 45)])], tags=["acid"])
add(C, "Reese Bass", [bass(o1_wave="Saw", o2_wave="Saw", o2_level=100, o2_fine=18, unison=3, uni_detune=12, f_cutoff=900, f_env=10, *[fx(1, "Phaser", 40, 15, 40, 30)])], tags=["dnb", "reese"])
add(C, "FM Bass", [fm(0, 1, 45, 2, 20, e={"Mod Decay": 20}, polyMode="Mono", voices=1, a_dec=0.6, a_sus=60, a_rel=0.1)], tags=["fm", "80s"])
add(C, "Slap Synth Bass", [fm(1, 1, 55, 3, 25, e={"Mod Decay": 10}, polyMode="Mono", voices=1, a_dec=0.4, a_sus=40, a_rel=0.08, *[COMP])], tags=["slap", "fm"])
add(C, "Funky Pulse Bass", [bass(o1_wave="Pulse", o1_pw=30, f_cutoff=700, f_res=35, f_env=55, fe_dec=0.15, fe_sus=10)], tags=["funk"])
add(C, "Wobble Bass", [bass(o1_wave="Saw", o2_wave="Square", o2_level=60, f_cutoff=400, f_res=45, lfo1_cutoff=70, lfo1_rate=4, lfo1_delay=0, *[fx(2, "Drive", 50, 20, 60, 55)])], tags=["dubstep"])
add(C, "Hoover Bass", [bass(o1_wave="Pulse", o1_pw=20, unison=5, uni_detune=35, f_cutoff=1500, lfo1_pw=50, lfo1_rate=3, polyMode="Legato", glide=120)], tags=["rave"])
add(C, "Pluck Bass", [bass(o1_wave="Saw", f_cutoff=250, f_res=25, f_env=70, fe_dec=0.12, fe_sus=0, a_dec=0.3, a_sus=0)], tags=["short"])
add(C, "Synth Pop Bass", [bass(o1_wave="Saw", o2_wave="Saw", o2_semi=-12, o2_level=60, f_cutoff=800, f_env=35, fe_dec=0.25)], tags=["80s", "pop"])
add(C, "Growl Bass", [bass(o1_wave="Saw", fm=35, o2_wave="Square", o2_semi=7, o2_level=50, f_type="BP12", f_cutoff=700, f_res=55, lfo2_dest="Cutoff", lfo2_rate=5, lfo2_amount=40, *[fx(2, "Drive", 60, 30, 50, 60)])], tags=["growl"])
add(C, "Rubber Bass", [bass(o1_wave="Triangle", f_cutoff=400, f_env=50, fe_dec=0.2, polyMode="Legato", glide=80)], tags=["bouncy"])
add(C, "Sync Bass", [bass(o1_wave="Saw", o2_wave="Saw", o2_sync=True, o2_semi=19, o2_level=80, o1_level=0, f_cutoff=1500, f_env=30, lfo2_dest="Pitch", lfo2_amount=0)], tags=["sync"])
add(C, "Electro Bass", [bass(o1_wave="Square", o2_wave="Saw", o2_level=70, o2_semi=12, f_cutoff=900, f_res=20, f_env=40, *[fx(1, "Bitcrush", 20, 20, 50, 30)])], tags=["electro"])
add(C, "Analog Fat Bass", [bass(o1_wave="Saw", o2_wave="Saw", o2_level=90, o2_fine=9, sub_level=60, f_cutoff=450, f_env=35, drift=40, *[fx(1, "Drive", 25, 15, 55, 35)])], tags=["fat"])
add(C, "Disco Octave Bass", [bass(o1_wave="Saw", f_cutoff=900, f_env=40, fe_dec=0.15, a_dec=0.25, a_sus=0, polyMode="Poly", voices=4)], tags=["disco"])
add(C, "Wood Synth Bass", [pluck(e={"Brightness": 45, "Decay": 40, "Damping": 50, "Body": 60, "Mute": 90}, polyMode="Mono", voices=1), bass(*[SUB], volume=-8)], tags=["hybrid"])
add(C, "Talking Bass", [bass(o1_wave="Saw", f_type="BP12", f_cutoff=600, f_res=60, f_env=60, fe_dec=0.4, fe_sus=10, lfo2_dest="Cutoff", lfo2_rate=1.5, lfo2_amount=30)], tags=["vocal"])
add(C, "Trance Rolling Bass", [bass(o1_wave="Saw", f_cutoff=600, f_res=20, f_env=50, fe_dec=0.1, fe_sus=0, a_dec=0.18, a_sus=0, a_rel=0.05)], tags=["trance"])


# ================================================================ 15-18 Leads
def lead(*ds, **kv):
    base = dict(polyMode="Legato", voices=1, glide=40, o1_wave="Saw", f_cutoff=2500, f_res=20, f_env=25, fe_dec=0.4, fe_sus=50,
                a_att=0.005, a_dec=0.6, a_sus=90, a_rel=0.25, lfo1_pitch=12, lfo1_rate=5.5, lfo1_delay=0.5, send1=20, send2=20, bendRange=2)
    apply_dicts(base, ds, kv)
    return analog(**base)


LDLY = dict(dly_div="1/8D", dly_fb=30, dly_level=-6)
C = "Classic Leads"
add(C, "Mini Lead", [lead(o2_wave="Saw", o2_fine=-8, o2_level=80, f_drive=25)], g=merge(ROOM, LDLY), tags=["minimoog style"])
add(C, "Square Lead", [lead(o1_wave="Square", f_cutoff=2000)], g=merge(ROOM, LDLY), tags=["square"])
add(C, "Prophet Style Lead", [lead(o2_wave="Pulse", o2_level=80, o2_pw=35, f_cutoff=1800, f_env=40, *[CHORUS])], g=merge(ROOM, LDLY), tags=["poly lead"])
add(C, "Sync Lead", [lead(o2_wave="Saw", o2_sync=True, o2_semi=12, o2_level=90, o1_level=0, lfo2_dest="Pitch", lfo2_amount=0, f_cutoff=4000)], g=merge(ROOM, LDLY), tags=["sync"])
add(C, "Pulse Lead", [lead(o1_wave="Pulse", o1_pw=25, lfo1_pw=30, lfo1_rate=0.8, lfo1_pitch=8)], g=merge(ROOM, LDLY), tags=["pwm"])
add(C, "Funk Lead", [lead(f_cutoff=900, f_res=40, f_env=60, fe_dec=0.25, fe_sus=20, glide=20)], g=merge(ROOM, LDLY), tags=["funk"])
add(C, "Whistle Lead", [lead(o1_wave="Sine", f_type="Off", lfo1_pitch=20, glide=70, noise=5)],
    g=merge(HALL, LDLY), tags=["whistle"])
add(C, "Brass Lead", [lead(o2_wave="Saw", o2_level=80, o2_fine=6, f_cutoff=900, f_env=55, fe_att=0.08, fe_dec=0.5, fe_sus=60)], g=merge(ROOM, LDLY), tags=["brassy"])
add(C, "Octave Lead", [lead(o2_wave="Saw", o2_semi=12, o2_level=60)], g=merge(ROOM, LDLY), tags=["octave"])
add(C, "Fifth Lead", [lead(o2_wave="Saw", o2_semi=7, o2_level=70, f_cutoff=2200)], g=merge(ROOM, LDLY), tags=["fifth"])
add(C, "Chiptune Lead", [lead(o1_wave="Pulse", o1_pw=12, f_type="Off", glide=0, lfo1_pitch=0, *[fx(1, "Bitcrush", 50, 30, 80, 60)])], g=ROOM, tags=["8-bit"])
add(C, "Portamento Lead", [lead(glide=220, o2_wave="Triangle", o2_level=60)], g=merge(ROOM, LDLY), tags=["glide"])
add(C, "Vintage Mono", [lead(o1_wave="Triangle", o2_wave="Saw", o2_level=50, drift=60, f_cutoff=1600, f_drive=35)], g=merge(ROOM, LDLY), tags=["vintage"])
add(C, "Lucky Lead", [lead(o1_wave="Square", o2_wave="Saw", o2_level=70, o2_fine=12, glide=90, f_cutoff=1400, f_res=35)], g=merge(HALL, LDLY), tags=["prog"])
add(C, "Soft Saw Lead", [lead(f_cutoff=1500, f_res=10, a_att=0.05)], g=merge(HALL, LDLY), tags=["mellow"])
add(C, "Tri Lead", [lead(o1_wave="Triangle", f_type="Off", lfo1_pitch=15)], g=merge(HALL, LDLY), tags=["pure"])
add(C, "Resonant Lead", [lead(f_cutoff=1200, f_res=65, f_env=35)], g=merge(ROOM, LDLY), tags=["resonant"])
add(C, "Synth Horn Lead", [lead(o1_wave="Saw", o2_wave="Saw", o2_fine=10, o2_level=90, f_cutoff=700, f_env=60, fe_att=0.1, fe_dec=0.6, fe_sus=40, a_att=0.04)], g=merge(HALL, LDLY), tags=["horn"])
add(C, "Unison Classic", [lead(unison=3, uni_detune=15, polyMode="Mono")], g=merge(ROOM, LDLY), tags=["fat"])
add(C, "Talkbox Style", [lead(f_type="BP12", f_cutoff=900, f_res=55, mw_cutoff=60, lfo2_dest="Cutoff", lfo2_rate=2.0, lfo2_amount=25)], g=merge(ROOM, LDLY), tags=["vocal"])

C = "Hard Leads"
HARD = dict(o2_wave="Saw", o2_level=90, o2_fine=12, unison=5, uni_detune=25, f_cutoff=4000, f_res=15, *[fx(2, "Drive", 55, 20, 60, 60)])
add(C, "Screamer", [lead(*[HARD])], g=merge(ROOM, LDLY), tags=["distorted"])
add(C, "Supersaw Lead", [lead(unison=7, uni_detune=35, f_cutoff=6000, polyMode="Mono", *[CHORUS])], g=merge(HALL, LDLY), tags=["trance"])
add(C, "Distorted Square", [lead(o1_wave="Square", *[fx(1, "Drive", 75, 10, 55, 80)])], g=merge(ROOM, LDLY), tags=["fuzz"])
add(C, "Hard Sync Scream", [lead(o2_wave="Saw", o2_sync=True, o2_semi=17, o2_level=100, o1_level=0, lfo2_dest="Pitch", lfo2_amount=0, f_cutoff=6000, *[fx(2, "Drive", 60, 25, 60, 60)])],
    g=merge(ROOM, LDLY), tags=["sync"])
add(C, "Rave Stab Lead", [lead(o1_wave="Pulse", o1_pw=20, unison=7, uni_detune=40, polyMode="Poly", voices=8, a_dec=0.5, a_sus=30, f_cutoff=3000, f_env=40, fe_dec=0.2)], g=merge(HALL, LDLY), tags=["rave"])
add(C, "Guitar Synth Lead", [pluck(e={"Brightness": 80, "Decay": 85, "Damping": 25, "Body": 20}, polyMode="Legato", voices=1, glide=30, lfo1_pitch=10, lfo1_delay=0.4,
                                    *[fx(1, "Drive", 80, 20, 60, 85)], *[fx(2, "Chorus", 30, 30, 50, 25)])], g=merge(ROOM, LDLY), tags=["guitar"])
add(C, "Bitcrushed Lead", [lead(o1_wave="Square", *[fx(1, "Bitcrush", 70, 40, 70, 70)])], g=merge(ROOM, LDLY), tags=["digital"])
add(C, "Hard FM Lead", [fm(0, 1, 60, 3, 40, e={"Mod Decay": 100, "Feedback": 35}, polyMode="Legato", voices=1, glide=30, lfo1_pitch=12, lfo1_delay=0.4, *[fx(2, "Drive", 40, 20, 60, 50)])],
    g=merge(ROOM, LDLY), tags=["fm"])
add(C, "Acid Scream", [lead(f_cutoff=800, f_res=85, f_env=75, fe_dec=0.3, fe_sus=30, *[fx(2, "Drive", 70, 30, 60, 70)])], g=merge(ROOM, LDLY), tags=["acid"])
add(C, "Big Room Lead", [lead(unison=7, uni_detune=30, o2_wave="Square", o2_level=60, polyMode="Poly", voices=8, f_cutoff=5000, send1=40, *[fx(2, "Drive", 35, 20, 60, 40)])],
    g=merge(HALL, LDLY), tags=["edm"])
add(C, "Laser Lead", [lead(o1_wave="Saw", f_cutoff=6000, lfo2_dest="Pitch", lfo2_shape="Saw Down", lfo2_rate=8, lfo2_amount=8)], g=merge(ROOM, LDLY), tags=["sci-fi"])
add(C, "Overdrive Organ Lead", [organ("888888888", polyMode="Legato", voices=1, glide=50, *[ROT_FAST], *[fx(2, "Drive", 80, 25, 55, 75)])], g=ROOM, tags=["organ"])
add(C, "Fuzz Bass Lead", [lead(transpose=-12, o1_wave="Square", *[fx(1, "Drive", 90, 10, 50, 90)])], g=ROOM, tags=["fuzz"])
add(C, "Growl Lead", [lead(fm=45, o2_wave="Square", o2_level=60, o2_semi=7, f_type="BP12", f_cutoff=1500, f_res=50, *[fx(2, "Drive", 60, 20, 60, 60)])], g=merge(ROOM, LDLY), tags=["growl"])
add(C, "Chainsaw", [lead(o1_wave="Saw", o2_wave="Saw", o2_level=100, o2_fine=30, unison=7, uni_detune=50, *[fx(1, "Drive", 85, 0, 70, 80)])], g=ROOM, tags=["aggressive"])
add(C, "Hard Pulse Arp", [lead(o1_wave="Pulse", o1_pw=10, polyMode="Poly", voices=8, a_dec=0.25, a_sus=0, f_cutoff=3500, f_env=45, fe_dec=0.12, *[fx(2, "Drive", 30, 20, 60, 40)])],
    g=merge(ROOM, dict(dly_div="1/16", dly_fb=40)), tags=["arp"])
add(C, "Metal Lead", [lead(o1_wave="Saw", fm=60, o2_wave="Sine", o2_semi=19, o2_level=0, *[fx(2, "Drive", 50, 20, 60, 55)])], g=merge(ROOM, LDLY), tags=["metallic"])
add(C, "Wide Hard Lead", [lead(*[HARD], uni_spread=100)], g=merge(HALL, LDLY), tags=["wide"])
add(C, "Sirens", [lead(o1_wave="Square", lfo2_dest="Pitch", lfo2_shape="Triangle", lfo2_rate=0.6, lfo2_amount=40, *[fx(2, "Drive", 40, 20, 60, 40)])], g=HALL, tags=["siren"])
add(C, "Hardstyle Lead", [lead(unison=7, uni_detune=32, polyMode="Poly", voices=8, f_cutoff=4000, lfo1_pitch=0, *[fx(1, "Drive", 65, 30, 50, 70)], *[fx(3, "Reverb", 50, 20, 50, 25)])],
    g=HALL, tags=["hardstyle"])

C = "Soft Leads"
add(C, "Concert Flute", [sample("Flute", a_att=0.05, a_rel=0.4, send1=35, polyMode="Legato", voices=1, glide=30)], g=HALL, tags=["flute", "real"])
add(C, "Clarinet", [sample("Clarinet", a_att=0.04, a_rel=0.4, send1=30, polyMode="Legato", voices=1, glide=25)], g=HALL, tags=["clarinet", "real"])
add(C, "Oboe", [sample("Oboe", a_att=0.04, a_rel=0.35, send1=30, polyMode="Legato", voices=1, glide=25)], g=HALL, tags=["oboe", "real"])
add(C, "Bassoon", [sample("Bassoon", a_att=0.05, a_rel=0.4, send1=30, polyMode="Legato", voices=1, glide=25)], g=HALL, tags=["bassoon", "real"])
add(C, "Sine Lead", [lead(o1_wave="Sine", f_type="Off", a_att=0.03)], g=merge(HALL, LDLY), tags=["pure"])
add(C, "Ocarina Style", [lead(o1_wave="Triangle", f_type="LP12", f_cutoff=1800, noise=4, a_att=0.04, lfo1_pitch=10)], g=merge(HALL, LDLY), tags=["ocarina"])
add(C, "Breathy Pan Flute", [lead(o1_wave="Sine", o2_wave="Triangle", o2_semi=12, o2_level=20, noise=14, f_type="LP12", f_cutoff=3000, a_att=0.06)], g=merge(HALL, LDLY), tags=["pan flute"])
add(C, "Soft Square", [lead(o1_wave="Square", f_cutoff=1000, f_res=5, a_att=0.04)], g=merge(HALL, LDLY), tags=["mellow"])
add(C, "Vocal Lead", [choir("a", "soprano", e={"Singers": 0, "Humanize": 50}, polyMode="Legato", voices=1, glide=60, a_att=0.08)], g=merge(HALL, LDLY), tags=["voice"])
add(C, "Flute and Sine", [sample("Flute", a_att=0.05, polyMode="Legato", voices=1, glide=30), lead(o1_wave="Sine", f_type="Off", volume=-10)], g=merge(HALL, LDLY), tags=["layer"])
add(C, "Muted Trumpet Lead", [sample("Trumpet", e={"Tone": 20}, f_type="BP12", f_cutoff=1600, f_res=20, f_env=0, a_att=0.05, polyMode="Legato", voices=1, glide=20, send1=30)],
    g=merge(HALL, LDLY), tags=["muted"])
add(C, "Glass Lead", [fm(0, 3, 15, 1, 0, e={"Mod Decay": 100}, polyMode="Legato", voices=1, glide=40, a_att=0.05, lfo1_pitch=10, lfo1_delay=0.5)], g=merge(HALL, LDLY), tags=["fm"])
add(C, "Whisper Lead", [lead(o1_wave="Triangle", noise=25, f_type="BP12", f_cutoff=2000, f_res=30, a_att=0.08)], g=merge(HALL, LDLY), tags=["airy"])
add(C, "Soft Saw", [lead(f_cutoff=1100, f_res=5, f_env=10, a_att=0.06, *[CHORUS])], g=merge(HALL, LDLY), tags=["warm"])
add(C, "Theremin Style", [lead(o1_wave="Sine", f_type="Off", glide=400, lfo1_pitch=25, lfo1_rate=6, lfo1_delay=0.2, a_att=0.1)], g=merge(HALL, LDLY), tags=["theremin"])
add(C, "Recorder Style", [lead(o1_wave="Triangle", o2_wave="Sine", o2_semi=12, o2_level=30, f_type="Off", noise=6, lfo1_pitch=4)], g=merge(ROOM, LDLY), tags=["recorder"])
add(C, "Soft Horn Lead", [sample("French Horn", a_att=0.08, a_rel=0.5, polyMode="Legato", voices=1, glide=30, send1=35)], g=merge(HALL, LDLY), tags=["horn", "real"])
add(C, "Violin Lead", [sample("Solo Violin", a_att=0.06, a_rel=0.5, polyMode="Legato", voices=1, glide=40, send1=35)], g=merge(HALL, LDLY), tags=["violin", "real"])
add(C, "Chiff Organ Lead", [organ("008000040", polyMode="Legato", voices=1, glide=30, *[ROT_SLOW])], g=merge(ROOM, LDLY), tags=["organ"])
add(C, "Dream Lead", [lead(o1_wave="Triangle", o2_wave="Sine", o2_semi=12, o2_level=40, f_type="Off", send1=50, send2=40, a_att=0.05)], g=merge(CATHEDRAL, LDLY), tags=["ambient"])

C = "Oscillators"
OSC = dict(polyMode="Poly", voices=16, glide=0, lfo1_pitch=0, send1=10, send2=0, f_type="Off", f_env=0, a_att=0.003, a_sus=100, a_rel=0.15)
add(C, "Init Saw", [lead(o1_wave="Saw", *[OSC])], tags=["init", "saw"])
add(C, "Init Square", [lead(o1_wave="Square", *[OSC])], tags=["init", "square"])
add(C, "Init Pulse 25", [lead(o1_wave="Pulse", o1_pw=25, *[OSC])], tags=["init", "pulse"])
add(C, "Init Triangle", [lead(o1_wave="Triangle", *[OSC])], tags=["init", "triangle"])
add(C, "Init Sine", [lead(o1_wave="Sine", *[OSC])], tags=["init", "sine"])
add(C, "Two Saws Detuned", [lead(o1_wave="Saw", o2_wave="Saw", o2_level=100, o2_fine=10, *[OSC])], tags=["detune"])
add(C, "Saw Plus Sub", [lead(o1_wave="Saw", sub_level=70, *[OSC])], tags=["sub"])
add(C, "PWM Sweep", [lead(o1_wave="Pulse", lfo1_pw=80, lfo1_rate=0.5, *[OSC])], tags=["pwm"])
add(C, "Hard Sync Osc", [lead(o1_wave="Saw", o2_wave="Saw", o2_sync=True, o2_semi=12, o2_level=100, o1_level=0, *[OSC])], tags=["sync"])
add(C, "Cross Mod Osc", [lead(o1_wave="Saw", fm=40, o2_wave="Sine", o2_semi=7, o2_level=0, *[OSC])], tags=["fm"])
add(C, "Noise Source", [lead(o1_level=0, noise=80, f_type="LP12", f_cutoff=6000, **{k: v for k, v in OSC.items() if k != "f_type"})], tags=["noise"])
add(C, "Supersaw Osc", [lead(o1_wave="Saw", unison=7, uni_detune=35, *[OSC])], tags=["supersaw"])
add(C, "Octave Squares", [lead(o1_wave="Square", o2_wave="Square", o2_semi=12, o2_level=60, *[OSC])], tags=["octave"])
add(C, "FM Sine Pair", [fm(0, 2, 25, 1, 0, e={"Mod Decay": 100}, a_sus=100, a_rel=0.15)], tags=["fm"])
add(C, "FM Bright Pair", [fm(1, 3, 40, 5, 25, e={"Mod Decay": 100}, a_sus=100, a_rel=0.15)], tags=["fm"])
add(C, "Drawbar Sine", [organ("008000000", velAmp=0)], tags=["organ", "sine"])
add(C, "Formant Osc", [choir("a", "tenor", e={"Singers": 0, "Humanize": 0, "Vowel Move": 0, "Breath": 0}, a_att=0.01, a_rel=0.15, send1=10)], tags=["vowel"])
add(C, "Karplus String Osc", [pluck(e={"Decay": 80, "Body": 0})], tags=["string"])
add(C, "Modal Bar Osc", [mallet("Marimba", e={"Decay": 60})], tags=["modal"])
add(C, "Grain Cloud Osc", [gran("Pulse Sweep", e={"Grain Size": 50, "Density": 60}, a_att=0.01, a_rel=0.3, send1=10)], tags=["granular"])

# ================================================================ 19-21 Guitars and basses
C = "AC Guitars"
add(C, "Acoustic Steel", [sample("Acoustic Guitar", send1=18)], g=ROOM, tags=["steel", "real"])
add(C, "Acoustic Bright", [sample("Acoustic Guitar", e={"Tone": 70, "Vel Tone": 70}, *[COMP])], g=ROOM, tags=["bright"])
add(C, "Acoustic Warm", [sample("Acoustic Guitar", e={"Tone": 30}, send1=22)], g=ROOM, tags=["warm"])
add(C, "Twelve String", [sample("Acoustic Guitar"), sample("Acoustic Guitar", transpose=12, fine=6, volume=-8, keyHi=76, e={"Tone": 65})], g=ROOM, tags=["12-string"])
add(C, "Wide Doubled Acoustic", [sample("Acoustic Guitar", pan=-60, fine=-4), sample("Acoustic Guitar", pan=60, fine=4, e={"Start": 10})], g=ROOM, tags=["double tracked"])
add(C, "Nylon Guitar", [pluck(e={"Brightness": 42, "Decay": 58, "Damping": 55, "Pick Pos": 18, "Body": 75, "Pick Hard": 25, "Detune": 10}, send1=22)], g=ROOM, tags=["nylon", "modelled"])
add(C, "Classical Nylon", [pluck(e={"Brightness": 38, "Decay": 62, "Damping": 60, "Pick Pos": 20, "Body": 85, "Pick Hard": 20}, send1=30)], g=HALL, tags=["classical"])
add(C, "Steel String Modelled", [pluck(e={"Brightness": 70, "Decay": 65, "Damping": 35, "Pick Pos": 14, "Body": 65, "Pick Hard": 55, "Detune": 25})], g=ROOM, tags=["modelled"])
add(C, "Folk Strummer", [sample("Acoustic Guitar", e={"Vel Tone": 60}, *[CHORUS], send1=20)], g=ROOM, tags=["folk"])
add(C, "Fingerstyle", [sample("Acoustic Guitar", e={"Tone": 45}, velAmp=95)], g=ROOM, tags=["fingerstyle"])
add(C, "Ambient Acoustic", [sample("Acoustic Guitar", send1=50, send2=35)], g=merge(CATHEDRAL, dict(dly_div="1/4D", dly_fb=45)), tags=["ambient"])
add(C, "Acoustic and Strings", [sample("Acoustic Guitar"), sample("Violin Section", volume=-14, a_att=0.6, a_rel=1.5, send1=40)], g=HALL, tags=["layer"])
add(C, "Lo-Fi Acoustic", [sample("Acoustic Guitar", e={"Tone": 25}, f_type="LP12", f_cutoff=2500, f_env=0, *[fx(1, "Bitcrush", 25, 15, 30, 40)], *[fx(2, "Chorus", 40, 15, 50, 35)])], g=ROOM, tags=["lofi"])
add(C, "Harp Guitar", [sample("Acoustic Guitar"), sample("Concert Harp", volume=-10, keyHi=52)], g=ROOM, tags=["hybrid"])
add(C, "Mandolin Style", [pluck(e={"Brightness": 85, "Decay": 40, "Detune": 55, "Pick Pos": 8, "Body": 45, "Pick Hard": 80}, transpose=12)], g=ROOM, tags=["mandolin"])
add(C, "Ukulele Style", [pluck(e={"Brightness": 55, "Decay": 35, "Damping": 50, "Pick Pos": 22, "Body": 60, "Pick Hard": 30}, transpose=12)], g=ROOM, tags=["ukulele"])
add(C, "Bouzouki Style", [pluck(e={"Brightness": 80, "Decay": 55, "Detune": 70, "Body": 50, "Pick Hard": 75}), pluck(transpose=12, volume=-8, e={"Detune": 70, "Brightness": 80})], g=ROOM, tags=["world"])
add(C, "Sitar Style", [pluck(e={"Brightness": 95, "Decay": 75, "Damping": 10, "Pick Pos": 4, "Body": 30, "Pick Hard": 95}, lfo2_dest="Pitch", lfo2_amount=0, *[fx(1, "Flanger", 20, 20, 80, 20)])],
    g=HALL, tags=["sitar"])
add(C, "Campfire", [sample("Acoustic Guitar", e={"Tone": 40}, send1=12), pluck(volume=-12, e={"Brightness": 50, "Body": 70})], g=ROOM, tags=["warm"])
add(C, "Acoustic Pad Guitar", [gran("Acoustic Guitar", e={"Grain Size": 70, "Density": 65, "Spray": 10, "Position": 10}, a_att=0.8), sample("Acoustic Guitar", volume=-8)], g=CATHEDRAL, tags=["granular"])

C = "EL Guitars"
add(C, "Clean Electric", [sample("Electric Guitar Clean", send1=15)], g=ROOM, tags=["clean", "real"])
add(C, "Clean Chorus", [sample("Electric Guitar Clean", *[CHORUS])], g=ROOM, tags=["chorus"])
add(C, "Jazz Box", [sample("Emily Guitar", e={"Tone": 25}, send1=18)], g=ROOM, tags=["jazz"])
add(C, "Funk Rhythm", [sample("Electric Guitar Clean", e={"Tone": 70}, *[fx(1, "Filter", 50, 0, 40, 0)], *[COMP])], g=ROOM, tags=["funk"])
add(C, "Crunch", [sample("Electric Guitar Clean", *[fx(1, "Drive", 45, 20, 55, 70)], *[COMP])], g=ROOM, tags=["crunch"])
add(C, "Overdrive Rhythm", [sample("Emily Guitar", *[fx(1, "Drive", 65, 25, 55, 85)], *[fx(2, "Compressor", 50, 50, 50, 100)])], g=ROOM, tags=["overdrive"])
add(C, "Lead Distortion", [sample("Emily Guitar", polyMode="Legato", voices=1, glide=15, send2=30, *[fx(1, "Drive", 85, 25, 60, 95)], *[fx(2, "Compressor", 60, 50, 50, 100)])],
    g=merge(HALL, LDLY), tags=["lead", "distortion"])
add(C, "Surf Tremolo", [sample("Electric Guitar Clean", send1=45, *[fx(1, "Tremolo", 55, 55, 0, 100)])], g=HALL, tags=["surf"])
add(C, "Ambient Swell", [sample("Electric Guitar Clean", a_att=0.6, a_rel=2.0, send1=55, send2=40, *[CHORUS])], g=merge(CATHEDRAL, dict(dly_div="1/4D", dly_fb=55)), tags=["swell", "ambient"])
add(C, "Phaser Guitar", [sample("Electric Guitar Clean", *[PHASER])], g=ROOM, tags=["phaser"])
add(C, "Rotary Guitar", [sample("Emily Guitar", *[ROT_SLOW])], g=ROOM, tags=["rotary"])
add(C, "Muted Pluck Guitar", [sample("Electric Guitar Clean", a_rel=0.08, a_dec=0.25, a_sus=0, e={"Tone": 40}, *[COMP])], g=ROOM, tags=["muted"])
add(C, "Doubled Electric", [sample("Electric Guitar Clean", pan=-65, fine=-4), sample("Emily Guitar", pan=65, fine=4)], g=ROOM, tags=["wide"])
add(C, "Modelled Clean", [pluck(e={"Brightness": 65, "Decay": 70, "Damping": 40, "Pick Pos": 12, "Body": 10, "Pick Hard": 55}, *[CHORUS])], g=ROOM, tags=["modelled"])
add(C, "Modelled Fuzz", [pluck(e={"Brightness": 75, "Decay": 85, "Body": 0, "Pick Hard": 70}, *[fx(1, "Drive", 95, 10, 50, 95)], *[fx(2, "Compressor", 60, 50, 40, 100)])], g=ROOM, tags=["fuzz"])
add(C, "Power Chords", [sample("Emily Guitar", *[fx(1, "Drive", 80, 20, 55, 90)]), sample("Emily Guitar", transpose=7, volume=-4, *[fx(1, "Drive", 80, 20, 55, 90)])], g=ROOM, tags=["rock"])
add(C, "Echo Picking", [sample("Electric Guitar Clean", send2=50)], g=merge(ROOM, dict(dly_div="1/8D", dly_fb=45, dly_level=-3)), tags=["delay"])
add(C, "Lo-Fi Guitar", [sample("Emily Guitar", e={"Tone": 25}, f_type="LP12", f_cutoff=2400, f_env=0, *[fx(1, "Chorus", 60, 12, 50, 45)], *[fx(2, "Bitcrush", 20, 10, 40, 30)])], g=ROOM, tags=["lofi"])
add(C, "Clean and Pad", [sample("Electric Guitar Clean"), warm_pad(volume=-16, f_cutoff=1500)], g=HALL, tags=["layer"])
add(C, "Wah Style", [sample("Emily Guitar", *[fx(1, "Filter", 55, 35, 70, 85)], *[fx(2, "Drive", 40, 20, 55, 50)])], g=ROOM, tags=["wah"])

C = "Bass Guitars"
BG = dict(send1=4, voices=8)
add(C, "Finger Bass", [sample("Bass Black", *[BG])], tags=["finger", "real"])
add(C, "Finger Bass Warm", [sample("Bass Black", e={"Tone": 30}, *[BG])], tags=["warm"])
add(C, "Bright Bass", [sample("Bass Blue", e={"Tone": 65}, *[BG], *[COMP])], tags=["bright"])
add(C, "Pick Bass", [sample("Bass Blue", e={"Vel Tone": 80}, *[BG], *[COMP])], tags=["pick"])
add(C, "Growly Bass", [sample("Growly Bass", *[BG])], tags=["growl"])
add(C, "Fashion Bass", [sample("Fashion Bass", *[BG])], tags=["5-string"])
add(C, "Drive Bass", [sample("Growly Bass", *[BG], *[fx(1, "Drive", 50, 25, 50, 55)], *[COMP])], tags=["drive", "rock"])
add(C, "Motown Style", [sample("Bass Black", e={"Tone": 20}, f_type="LP12", f_cutoff=1200, f_env=0, a_rel=0.15, *[BG])], tags=["vintage", "flatwound"])
add(C, "Slap Style", [sample("Bass Blue", e={"Tone": 80, "Vel Tone": 90}, eq_mid=-4, eq_midFreq=500, eq_high=4, *[BG], *[COMP])], tags=["slap"])
add(C, "Fretless Style", [sample("Bass Black", polyMode="Legato", voices=1, glide=120, *[BG], *[fx(1, "Chorus", 35, 20, 50, 35)])], tags=["fretless"])
add(C, "Upright Bass", [sample("Solo Contrabass", a_att=0.01, a_dec=1.2, a_sus=0, a_rel=0.2, e={"Tone": 40})], tags=["upright", "jazz"])
add(C, "Pizz Upright", [sample("Cello Pizzicato", transpose=-12, *[BG]), sample("Solo Contrabass", a_att=0.01, a_dec=0.6, a_sus=0, volume=-10)], tags=["upright", "pizz"])
add(C, "Modelled Bass", [pluck(e={"Brightness": 45, "Decay": 55, "Damping": 50, "Pick Pos": 20, "Body": 10, "Pick Hard": 40}, *[BG])], tags=["modelled"])
add(C, "Muted Bass", [sample("Bass Black", a_dec=0.3, a_sus=0, a_rel=0.06, e={"Tone": 30}, *[BG])], tags=["muted", "palm"])
add(C, "Bass and Sub", [sample("Bass Black", *[BG]), bass(*[SUB], volume=-10, polyMode="Poly", voices=8)], tags=["sub", "layer"])
add(C, "Chorus Bass", [sample("Fashion Bass", *[BG], *[fx(1, "Chorus", 40, 25, 50, 40)])], tags=["chorus", "80s"])
add(C, "Fuzz Bass", [sample("Growly Bass", *[BG], *[fx(1, "Drive", 85, 30, 45, 75)])], tags=["fuzz"])
add(C, "Envelope Filter Bass", [sample("Bass Blue", *[BG], f_type="LP12", f_cutoff=400, f_res=50, f_env=60, fe_dec=0.25, fe_sus=10)], tags=["funk", "filter"])
add(C, "Deep Five String", [sample("Fashion Bass", e={"Tone": 35}, eq_low=3, *[BG])], tags=["deep"])
add(C, "Octave Bass", [sample("Bass Black", *[BG]), sample("Bass Black", transpose=12, volume=-10, *[BG])], tags=["octave"])

# ================================================================ 22 Choirs
C = "Choirs"
add(C, "Choir Aahs", [choir("a", "alto", e={"Singers": 100}), choir("a", "bass", transpose=-12, volume=-6, e={"Singers": 100})], g=CATHEDRAL, tags=["aah", "mixed"])
add(C, "Choir Oohs", [choir("u", "alto", e={"Singers": 100, "Brightness": 30}), choir("u", "tenor", transpose=-12, volume=-6, e={"Singers": 100})], g=CATHEDRAL, tags=["ooh"])
add(C, "Soprano Section", [choir("a", "soprano", e={"Singers": 100})], g=CATHEDRAL, tags=["soprano"])
add(C, "Alto Section", [choir("o", "alto", e={"Singers": 100})], g=CATHEDRAL, tags=["alto"])
add(C, "Tenor Section", [choir("a", "tenor", e={"Singers": 100})], g=CATHEDRAL, tags=["tenor"])
add(C, "Bass Section", [choir("o", "bass", e={"Singers": 100})], g=CATHEDRAL, tags=["bass"])
add(C, "Chamber Choir", [choir("a", "soprano", e={"Singers": 40}, pan=-30), choir("o", "alto", e={"Singers": 40}, pan=-10, volume=-2),
                         choir("a", "tenor", e={"Singers": 40}, pan=10, transpose=-12, volume=-3), choir("o", "bass", e={"Singers": 40}, pan=30, transpose=-12, volume=-3)],
    g=HALL, tags=["satb", "chamber"])
add(C, "Cathedral Choir", [choir("a", "alto", e={"Singers": 100}, send1=60), choir("o", "bass", transpose=-12, e={"Singers": 100}, volume=-4, send1=60)], g=CATHEDRAL, tags=["sacred"])
add(C, "Mmm Choir", [choir("u", "alto", e={"Brightness": 10, "Breath": 5}, f_type="LP12", f_cutoff=900, f_env=0)], g=HALL, tags=["hum"])
add(C, "Breathy Voices", [choir("a", "soprano", e={"Breath": 60, "Singers": 80}), gran("Breath Choir", volume=-10)], g=CATHEDRAL, tags=["breathy"])
add(C, "Vowel Morph Choir", [choir("a", "alto", e={"Vowel Move": 100, "Singers": 100}, lfo2_dest="Engine 1", lfo2_rate=0.15, lfo2_amount=80)], g=CATHEDRAL, tags=["morph"])
add(C, "Gospel Choir", [choir("o", "alto", e={"Singers": 100, "Brightness": 65}), organ("008800000", volume=-12, *[ROT_SLOW])], g=HALL, tags=["gospel"])
add(C, "Monk Chant", [choir("o", "bass", e={"Singers": 70, "Humanize": 25, "Brightness": 25}), choir("o", "tenor", e={"Singers": 70}, volume=-8)], g=CATHEDRAL, tags=["chant"])
add(C, "Angel Voices", [choir("i", "soprano", e={"Brightness": 80, "Singers": 100}, transpose=12, volume=-4), choir("a", "soprano", e={"Singers": 100})], g=CATHEDRAL, tags=["angelic", "high"])
add(C, "Choir and Strings", [choir("a", "alto", e={"Singers": 100}), sample("Violin Section", volume=-10, a_att=0.4, a_rel=1.5, send1=45),
                             sample("Cello Section", volume=-10, keyHi=60, a_att=0.4, send1=45)], g=CATHEDRAL, tags=["orchestral"])
add(C, "Synth Choir", [choir("a", "tenor", e={"Singers": 100, "Humanize": 15}, *[ENSEMBLE]), warm_pad(volume=-14, f_cutoff=1500)], g=HALL, tags=["synth"])
add(C, "Vocoder Style", [analog(o1_wave="Saw", o2_wave="Pulse", o2_level=70, unison=2, f_type="BP12", f_cutoff=1100, f_res=60, f_env=0, a_att=0.05, a_rel=0.4, lfo2_dest="Cutoff",
                                lfo2_rate=0.7, lfo2_amount=30, *[ENSEMBLE])], g=ROOM, tags=["robot"])
add(C, "Whisper Choir", [choir("a", "alto", e={"Breath": 100, "Brightness": 60}, volume=-2), gran("Air", volume=-12)], g=CATHEDRAL, tags=["whisper"])
add(C, "Epic Choir", [choir("a", "tenor", e={"Singers": 100, "Brightness": 70}), choir("o", "bass", transpose=-12, e={"Singers": 100}, volume=-3),
                      sample("Trombone", volume=-14, a_att=0.3, keyHi=60, send1=50)], g=CATHEDRAL, tags=["epic", "cinematic"])
add(C, "Choir Pad Long", [choir("o", "alto", a_att=1.5, a_rel=3, e={"Singers": 100}), gran("Breath Choir", a_att=2, volume=-10)], g=CATHEDRAL, tags=["pad"])

# ================================================================ 23 Brass
C = "Brass"
BRS = dict(a_att=0.03, a_rel=0.35, send1=28)
add(C, "Brass Section", [sample("Trumpet", *[BRS]), sample("French Horn", volume=-6, *[BRS]), sample("Trombone", volume=-5, keyHi=67, *[BRS])], g=HALL, tags=["section"])
add(C, "Solo Trumpet", [sample("Trumpet", polyMode="Legato", voices=1, glide=25, *[BRS])], g=HALL, tags=["trumpet", "solo"])
add(C, "French Horns", [sample("French Horn", *[BRS])], g=HALL, tags=["horn"])
add(C, "Trombones", [sample("Trombone", *[BRS])], g=HALL, tags=["trombone"])
add(C, "Tuba", [sample("Tuba", *[BRS])], g=HALL, tags=["tuba", "low"])
add(C, "Brass Stabs", [sample("Trumpet Staccato", send1=25), sample("Trombone Staccato", volume=-4, send1=25)], g=HALL, tags=["staccato", "stabs"])
add(C, "Trumpet Staccato", [sample("Trumpet Staccato", send1=25)], g=HALL, tags=["staccato"])
add(C, "Low Brass", [sample("Trombone", *[BRS]), sample("Tuba", volume=-4, *[BRS])], g=HALL, tags=["low", "cinematic"])
add(C, "Epic Horns", [sample("French Horn", *[BRS]), sample("French Horn", transpose=-12, volume=-6, *[BRS]), sample("Trombone", transpose=-12, volume=-8, *[BRS])], g=CATHEDRAL, tags=["epic"])
add(C, "Horn Swell", [sample("French Horn", a_att=0.8, a_rel=1.2, send1=40)], g=CATHEDRAL, tags=["swell"])
add(C, "Synth Brass", [analog(o1_wave="Saw", o2_wave="Saw", o2_fine=8, o2_level=90, unison=2, f_cutoff=900, f_res=15, f_env=55, fe_att=0.08, fe_dec=0.6, fe_sus=45,
                              a_att=0.03, a_rel=0.4, send1=25, *[CHORUS])], g=HALL, tags=["synth", "80s"])
add(C, "Jump Brass", [analog(o1_wave="Saw", o2_wave="Saw", o2_fine=12, o2_level=100, unison=3, uni_detune=18, f_cutoff=1500, f_env=40, fe_dec=0.3, fe_sus=60, a_rel=0.25, *[CHORUS])],
    g=HALL, tags=["synth", "stab"])
add(C, "FM Brass", [fm(0, 1, 40, 1, 20, e={"Mod Decay": 55, "Feedback": 25}, a_att=0.04, a_rel=0.3, send1=25)], g=HALL, tags=["fm"])
add(C, "Hybrid Brass", [sample("Trombone", *[BRS]), analog(o1_wave="Saw", unison=3, f_cutoff=1100, f_env=45, fe_att=0.1, fe_dec=0.6, a_att=0.05, a_rel=0.4, volume=-12)], g=HALL, tags=["hybrid"])
add(C, "Soft Horns", [sample("French Horn", e={"Tone": 25}, velAmp=60, *[BRS])], g=HALL, tags=["soft"])
add(C, "Brass Fanfare", [sample("Trumpet", *[BRS]), sample("Trumpet", transpose=12, volume=-10, keyHi=79, *[BRS]), sample("Trombone", transpose=-12, volume=-6, *[BRS])], g=HALL, tags=["fanfare"])
add(C, "Muted Brass", [sample("Trumpet", e={"Tone": 15}, f_type="BP12", f_cutoff=1400, f_res=25, f_env=0, *[BRS]), sample("Trombone", e={"Tone": 15}, f_type="LP12", f_cutoff=1200, f_env=0, volume=-6, *[BRS])],
    g=HALL, tags=["muted"])
add(C, "Funk Horns", [sample("Trumpet Staccato", *[COMP]), sample("Trombone Staccato", transpose=0, volume=-3, *[COMP]), analog(o1_wave="Saw", f_cutoff=1800, f_env=30, fe_dec=0.2, a_dec=0.3, a_sus=0, volume=-16)],
    g=ROOM, tags=["funk"])
add(C, "Brass and Strings", [sample("French Horn", *[BRS]), sample("Violin Section", volume=-10, a_att=0.2, a_rel=0.8, send1=40), sample("Cello Section", volume=-10, keyHi=60, a_att=0.2, send1=40)],
    g=HALL, tags=["orchestral"])
add(C, "Analog Horn Pad", [analog(o1_wave="Saw", o2_wave="Pulse", o2_level=70, f_cutoff=700, f_env=40, fe_att=0.5, fe_dec=1.5, fe_sus=50, a_att=0.4, a_rel=1.2, unison=3, send1=40, *[CHORUS])],
    g=HALL, tags=["pad"])

# ================================================================ 24 FX
C = "FX"
add(C, "Riser", [analog(o1_wave="Saw", unison=7, uni_detune=40, noise=30, f_cutoff=300, f_res=40, f_env=100, fe_att=4, fe_dec=0.5, fe_sus=100, a_att=4, a_rel=1, lfo2_dest="Pitch",
                        lfo2_shape="Saw Up", lfo2_rate=0.12, lfo2_amount=50, send1=40)], g=CATHEDRAL, tags=["riser", "build"])
add(C, "Down Sweep", [analog(o1_wave="Saw", noise=40, f_cutoff=8000, f_res=30, f_env=-80, fe_dec=3, fe_sus=0, a_dec=3, a_sus=0, a_rel=1, lfo2_dest="Pitch", lfo2_shape="Saw Down",
                             lfo2_rate=0.3, lfo2_amount=50, send1=40)], g=CATHEDRAL, tags=["downlifter"])
add(C, "Wind", [analog(o1_level=0, noise=100, f_type="BP12", f_cutoff=900, f_res=50, lfo2_shape="S&H", lfo2_dest="Cutoff", lfo2_rate=0.4, lfo2_amount=40, lfo1_cutoff=30, lfo1_rate=0.1,
                       a_att=1.5, a_rel=2, send1=50, voices=4)], g=CATHEDRAL, tags=["nature", "wind"])
add(C, "Ocean Waves", [analog(o1_level=0, noise=100, f_type="LP12", f_cutoff=1200, lfo2_dest="Amp", lfo2_shape="Sine", lfo2_rate=0.12, lfo2_amount=90, lfo1_cutoff=40, lfo1_rate=0.12,
                              a_att=2, a_rel=3, send1=45, voices=4)], g=CATHEDRAL, tags=["nature", "water"])
add(C, "Laser Zap", [analog(o1_wave="Square", f_type="Off", a_dec=0.25, a_sus=0, a_rel=0.05, lfo2_dest="Pitch", lfo2_shape="Saw Down", lfo2_rate=4, lfo2_amount=100, send2=30)],
    g=merge(ROOM, dict(dly_div="1/16", dly_fb=40)), tags=["sci-fi"])
add(C, "Impact Boom", [analog(o1_wave="Sine", sub_level=80, noise=20, f_cutoff=600, f_env=60, fe_dec=0.3, fe_sus=0, a_dec=3, a_sus=0, a_rel=2, lfo2_dest="Pitch", lfo2_shape="Saw Down",
                              lfo2_rate=0.33, lfo2_amount=30, transpose=-24, send1=60, *[fx(1, "Drive", 50, 20, 40, 45)])], g=CATHEDRAL, tags=["impact", "cinematic"])
add(C, "Glitch Grains", [gran("Metal", e={"Grain Size": 8, "Density": 75, "Spray": 80, "Pitch Spray": 60, "Reverse": 50}, a_att=0.01, a_rel=0.5, *[fx(1, "Bitcrush", 40, 30, 50, 40)])],
    g=HALL, tags=["glitch"])
add(C, "Alien Voices", [choir("a", "soprano", e={"Vowel Move": 100}, lfo2_dest="Engine 1", lfo2_shape="S&H", lfo2_rate=5, lfo2_amount=100, *[fx(1, "Flanger", 70, 30, 70, 50)])],
    g=CATHEDRAL, tags=["sci-fi", "vocal"])
add(C, "Radio Static", [analog(o1_level=0, noise=100, f_type="BP12", f_cutoff=2500, f_res=20, a_att=0.01, a_rel=0.2, *[fx(1, "Bitcrush", 70, 50, 60, 80)], *[fx(2, "Tremolo", 60, 85, 100, 100)])],
    g=ROOM, tags=["noise"])
add(C, "Space Drone FX", [gran("Air", transpose=-12, e={"Scan": 80, "Density": 75, "Spray": 50}, a_att=2), analog(o1_wave="Sine", lfo2_dest="Pitch", lfo2_rate=0.1, lfo2_amount=6, a_att=2, a_rel=3, volume=-10)],
    g=CATHEDRAL, tags=["space"])
add(C, "Metallic Hits", [mallet("Church Bell", e={"Stretch": 95, "Hardness": 100, "Decay": 40, "Noise": 60}, transpose=-12, send1=40)], g=CATHEDRAL, tags=["metal", "hit"])
add(C, "Reverse Swell", [sample("Steinway Grand", e={"Reverse": 100}, a_rel=0.2, send1=50)], g=CATHEDRAL, tags=["reverse"])
add(C, "Reverse Cymbal Style", [analog(o1_level=0, noise=100, f_type="HP12", f_cutoff=3000, a_att=2.5, a_dec=0.1, a_sus=100, a_rel=0.05, send1=40)], g=CATHEDRAL, tags=["reverse", "build"])
add(C, "Bubble", [analog(o1_wave="Sine", f_type="Off", a_dec=0.2, a_sus=0, a_rel=0.1, lfo2_dest="Pitch", lfo2_shape="Saw Up", lfo2_rate=12, lfo2_amount=25, send2=30)],
    g=merge(ROOM, dict(dly_div="1/16T", dly_fb=35)), tags=["cartoon", "water"])
add(C, "Haunted", [choir("u", "soprano", e={"Humanize": 100, "Breath": 50}, lfo1_pitch=40, lfo1_rate=4.5, lfo1_delay=0, a_att=1, send1=70)], g=CATHEDRAL, tags=["horror"])
add(C, "Siren FX", [analog(o1_wave="Saw", f_cutoff=3000, lfo2_dest="Pitch", lfo2_shape="Triangle", lfo2_rate=0.5, lfo2_amount=50, polyMode="Mono", voices=1, send1=30)], g=HALL, tags=["alarm"])
add(C, "Granular Rain", [gran("Glass", transpose=24, e={"Grain Size": 3, "Density": 100, "Spray": 100, "Pitch Spray": 100, "Spread": 100}, a_att=0.5, a_rel=2, volume=-4)], g=CATHEDRAL, tags=["texture"])
add(C, "Robot Talk", [fm(0, 2, 50, 7, 60, e={"Mod Decay": 100}, lfo2_dest="Engine 2", lfo2_shape="S&H", lfo2_rate=8, lfo2_amount=80, *[fx(1, "Bitcrush", 40, 40, 60, 50)])], g=ROOM, tags=["robot"])
add(C, "Heartbeat", [analog(o1_wave="Sine", f_type="LP12", f_cutoff=200, a_dec=0.18, a_sus=0, a_rel=0.1, transpose=-24, *[fx(1, "Drive", 30, 0, 40, 30)])], g=ROOM, tags=["pulse"])
add(C, "Tension Strings FX", [sample("Violin Tremolo", a_att=1.5, send1=50, lfo2_dest="Pitch", lfo2_shape="Saw Up", lfo2_rate=0.1, lfo2_amount=8)], g=CATHEDRAL, tags=["tension", "horror"])

# ================================================================ 25 Percussion
C = "Percussion"
KIT = dict(e={"Key Track": 0, "Loop": 0, "Vel Tone": 60}, a_rel=1.5, voices=32, send1=10)
add(C, "Rusty Kit", [sample("Rusty Kit", *[KIT])], g=ROOM, tags=["kit", "acoustic"])
add(C, "Rusty Kit Room", [sample("Rusty Kit", *[o(KIT, send1=35)])], g=merge(ROOM, dict(rev_size=45)), tags=["kit", "room"])
add(C, "Compressed Kit", [sample("Rusty Kit", *[KIT], *[fx(1, "Compressor", 80, 60, 70, 100)], *[fx(2, "Drive", 20, 10, 60, 30)])], g=ROOM, tags=["kit", "punchy"])
add(C, "Lo-Fi Kit", [sample("Rusty Kit", *[KIT], f_type="LP12", f_cutoff=4000, f_env=0, *[fx(1, "Bitcrush", 45, 30, 40, 55)], *[fx(2, "Compressor", 60, 50, 50, 100)])], g=ROOM, tags=["kit", "lofi"])
add(C, "Brush Kit", [sample("Rusty Brushes", *[KIT])], g=ROOM, tags=["kit", "brushes", "jazz"])
add(C, "Big Room Kit", [sample("Rusty Kit", *[o(KIT, send1=55)])], g=HALL, tags=["kit", "big"])
add(C, "Tight Dry Kit", [sample("Rusty Kit", *[o(KIT, send1=0)], a_dec=0.4, a_sus=40, a_rel=0.2)], tags=["kit", "dry"])
add(C, "Drive Kit", [sample("Rusty Kit", *[KIT], *[fx(1, "Drive", 60, 20, 50, 60)])], g=ROOM, tags=["kit", "distorted"])
add(C, "World Percussion", [sample("World Percussion", *[KIT])], g=ROOM, tags=["world", "latin"])
add(C, "Latin Percussion Room", [sample("World Percussion", *[o(KIT, send1=30)])], g=HALL, tags=["latin"])
add(C, "Orchestral Percussion", [sample("Orchestral Percussion", *[o(KIT, send1=40)])], g=HALL, tags=["orchestral"])
add(C, "Cinematic Hits", [sample("Orchestral Percussion", *[o(KIT, send1=55)], transpose=-5, *[fx(1, "Drive", 25, 10, 40, 35)])], g=CATHEDRAL, tags=["cinematic", "epic"])
add(C, "Kit and Percussion", [sample("Rusty Kit", keyHi=59, *[KIT]), sample("World Percussion", keyLo=60, *[KIT])], g=ROOM, tags=["combo"])
add(C, "Synth Drums", [analog(o1_wave="Sine", f_type="Off", a_dec=0.35, a_sus=0, a_rel=0.1, lfo2_dest="Pitch", lfo2_shape="Saw Down", lfo2_rate=6, lfo2_amount=40, keyHi=47),
                       analog(o1_level=0, noise=100, f_type="HP12", f_cutoff=6000, a_dec=0.08, a_sus=0, a_rel=0.05, keyLo=42, keyHi=46, volume=-6),
                       analog(o1_wave="Triangle", noise=60, f_cutoff=3000, a_dec=0.2, a_sus=0, a_rel=0.1, keyLo=37, keyHi=40, volume=-2)], g=ROOM, tags=["synth", "electronic"])
add(C, "Modelled Hand Drums", [mallet("Marimba", e={"Hardness": 30, "Decay": 15, "Stretch": 90, "Noise": 50}, transpose=-24, send1=15)], g=ROOM, tags=["modelled"])
add(C, "Metal Percussion", [mallet("Church Bell", e={"Hardness": 95, "Decay": 25, "Stretch": 80, "Noise": 30}, send1=20)], g=ROOM, tags=["metal", "industrial"])
add(C, "Parallel Smash Kit", [sample("Rusty Kit", *[KIT]), sample("Rusty Kit", volume=-8, *[KIT], *[fx(1, "Compressor", 100, 80, 80, 100)], *[fx(2, "Drive", 50, 10, 50, 60)])], g=ROOM, tags=["parallel", "rock"])
add(C, "Telephone Kit", [sample("Rusty Kit", *[KIT], f_type="BP12", f_cutoff=1500, f_res=30, f_env=0, *[fx(1, "Drive", 40, 10, 50, 40)])], g=ROOM, tags=["filtered"])
add(C, "Shaker Groove", [sample("World Percussion", *[KIT], *[fx(1, "Auto-Pan", 40, 45, 0, 100)])], g=ROOM, tags=["groove"])
add(C, "Timpani and Gong", [sample("Orchestral Percussion", *[o(KIT, send1=50)])], g=CATHEDRAL, tags=["orchestral", "timpani"])


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "Presets"
    counts = {}
    names = set()
    for p in ALL:
        counts[p.cat] = counts.get(p.cat, 0) + 1
        key = (p.cat, p.name)
        if key in names:
            raise SystemExit(f"duplicate preset {key}")
        names.add(key)
    bad = {c: n for c, n in counts.items() if n != 20}
    if len(counts) != 25 or bad:
        raise SystemExit(f"need 25 categories x 20: {len(counts)} categories, wrong counts {bad}")
    for p in ALL:
        d = os.path.join(out, p.cat)
        os.makedirs(d, exist_ok=True)
        safe = re.sub(r"[^A-Za-z0-9 ._-]", "", p.name)
        with open(os.path.join(d, safe + ".json"), "w") as fh:
            json.dump(p.to_json(), fh, indent=1)
    print(f"wrote {len(ALL)} presets in {len(counts)} categories")


if __name__ == "__main__":
    main()

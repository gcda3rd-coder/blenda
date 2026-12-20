# SPDX-License-Identifier: AGPL-3.0-or-later
# Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
#
# Builds Blenda's sample library from CC0 (public domain) multisample collections.
#   python3 Tools/build_library.py <sources_dir> <out_dir> [--lite] [--only name,name]
# Output: <out_dir>/<Category>/<Instrument>.sfz + <Instrument>/*.flac, and CREDITS.md.
# --lite writes the reduced set for the MPC edition (mono, fewer layers and takes, shorter tails).
import argparse
import io
import json
import math
import os
import re
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
import soundfile as sf
from scipy.signal import resample_poly

SR = 48000
NOTE_RE_UP = re.compile(r"(?<![A-Za-z])([A-G])(#|b|s)?(-?\d)(?![0-9])")
NOTE_RE_LO = re.compile(r"(?<![a-z])([a-g])(b|#)?(\d)(?=_)")
DYN_WORDS = {"ppp": 0, "pp": 1, "p": 2, "mp": 3, "mf": 4, "f": 5, "ff": 6, "fff": 7,
             "soft": 2, "quiet": 2, "med": 4, "medium": 4, "loud": 6, "hard": 6}
NAMES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}

SOURCES = {
    "VCSL": ("git", "VCSL", "Versilian Community Sample Library (VCSL) by Versilian Studios, CC0 1.0"),
    "VSCO": ("git", "VSCO-2-CE", "Versilian Studios Chamber Orchestra 2 Community Edition, CC0 1.0"),
    "RHODES": ("git", "jlearman.jRhodes3d", "jRhodes3d by Jeff Learman, CC0 1.0"),
    "SHINY": ("dir", "karoryfer.shinyguitar", "Shinyguitar by Karoryfer Samples, CC0 1.0"),
    "EMILY": ("dir", "karoryfer.emilyguitar", "Emilyguitar by Karoryfer Samples, CC0 1.0"),
    "BLUE": ("dir", "karoryfer.black-and-blue-basses", "Black And Blue Basses by Karoryfer Samples, CC0 1.0"),
    "GROWLY": ("dir", "karoryfer.growlybass", "Growlybass by Karoryfer Samples, CC0 1.0"),
    "FASHION": ("dir", "karoryfer.fashionbass", "Fashionbass by Karoryfer Samples, CC0 1.0"),
    "RUSTY": ("dir", "karoryfer.big-rusty-drums", "Big Rusty Drums by Karoryfer Samples, CC0 1.0"),
}

# ---------------------------------------------------------------- recipes
# include/exclude: regexes on the path. loop: sustained instrument (find loop points).
# maxlen: seconds (decaying instruments are also cut where they fall below -60 dB).
# layers: keep at most this many dynamics (evenly chosen). rr: keep at most this many takes.
# step: keep every Nth root note. channel: 'stereo' | 'mono'. rel_ms: fade length at the cut.
R = []


def recipe(name, category, source, include, exclude=None, loop=False, maxlen=8.0, layers=4, rr=2, step=1,
           detect=False, octave=None, rel_ms=200, gain_db=0.0, lowest=None, highest=None, attack_ms=3, notes_from=None, inharmonic=False):
    R.append(dict(name=name, category=category, source=source, include=include, exclude=exclude, loop=loop,
                  maxlen=maxlen, layers=layers, rr=rr, step=step, detect=detect, octave=octave, rel_ms=rel_ms,
                  gain_db=gain_db, lowest=lowest, highest=highest, attack_ms=attack_ms, notes_from=notes_from,
                  inharmonic=inharmonic))


# Pianos
recipe("Steinway Grand", "Pianos", "VCSL", r"Grand Piano, Steinway B/NoSus/.*Close", maxlen=12, layers=3, rr=1)
recipe("Kawai Grand", "Pianos", "VCSL", r"Grand Piano, Kawai/", exclude=r"_rel_|Rel|Legacy", maxlen=12, layers=4, rr=1)
recipe("Yamaha Upright", "Pianos", "VCSL", r"Upright Piano, Yamaha/", exclude=r"_Rel_", maxlen=10, layers=3, rr=1)
recipe("Upright Piano", "Pianos", "VSCO", r"Keys/Upright Piano/Player_dyn", maxlen=10, layers=3, rr=1, detect=True)
# Electric pianos
recipe("Rhodes Mk", "Electric Pianos", "RHODES", r"jRhodes3d-mono/.*\.flac$", maxlen=9, layers=5, rr=1)
recipe("FM Piano", "Electric Pianos", "VCSL", r"TX81Z/FM Piano/", maxlen=6, layers=3, rr=1)
# Keyboards
recipe("Harpsichord", "Keyboards", "VCSL", r"Harpsichord, Flemish/", exclude=r"Rel", maxlen=6, layers=2, rr=1)
recipe("Clavisynth", "Keyboards", "VCSL", r"TX81Z/Clavisynth/", maxlen=5, layers=3, rr=1)
recipe("Pipe Organ", "Keyboards", "VSCO", r"Keys/Organ/Loud/", loop=True, maxlen=6, layers=1, rr=1, detect=True, rel_ms=60)
recipe("Pipe Organ Soft", "Keyboards", "VSCO", r"Keys/Organ/Quiet/", loop=True, maxlen=6, layers=1, rr=1, detect=True, rel_ms=60)
# Strings
recipe("Violin Section", "Strings", "VSCO", r"Strings/Violin Section/susVib/", loop=True, maxlen=7, layers=2, rr=1)
recipe("Viola Section", "Strings", "VSCO", r"Strings/Viola Section/.*sus", loop=True, maxlen=7, layers=2, rr=1)
recipe("Cello Section", "Strings", "VSCO", r"Strings/Cello Section/susvib/", loop=True, maxlen=7, layers=2, rr=1)
recipe("Solo Contrabass", "Strings", "VSCO", r"Strings/Solo Contrabass/.*(Arco|arco|Sus|sus)", exclude=r"Pizz|pizz", loop=True, maxlen=7, layers=2, rr=1)
recipe("Solo Violin", "Strings", "VSCO", r"Strings/Solo Violin/.*ArcoVib", loop=True, maxlen=7, layers=2, rr=1)
recipe("Violin Pizzicato", "Strings", "VSCO", r"Strings/Violin Section/Pizz/", maxlen=2.5, layers=2, rr=2)
recipe("Cello Pizzicato", "Strings", "VSCO", r"Strings/Cello Section/pizzT/", maxlen=3, layers=2, rr=2)
recipe("Violin Tremolo", "Strings", "VSCO", r"Strings/Violin Section/Trem/", loop=True, maxlen=6, layers=1, rr=1)
recipe("Violin Spiccato", "Strings", "VSCO", r"Strings/Violin Section/Spic/", maxlen=1.2, layers=2, rr=2)
recipe("Concert Harp", "Strings", "VCSL", r"Concert Harp/", maxlen=8, layers=2, rr=1)
# Pitched percussion
recipe("Marimba", "Pitched Percussion", "VCSL", r"Struck Idiophones/Marimba/", maxlen=4, layers=3, rr=1)
recipe("Vibraphone", "Pitched Percussion", "VCSL", r"Struck Idiophones/Vibraphone/", exclude=r"bowed", maxlen=8, layers=3, rr=1, inharmonic=True)
recipe("Vibraphone Bowed", "Pitched Percussion", "VCSL", r"Struck Idiophones/Vibraphone/.*bowed", maxlen=8, layers=1, rr=1, inharmonic=True)
recipe("Xylophone", "Pitched Percussion", "VCSL", r"Struck Idiophones/Xylophone/.*(near|close|Main|far)", maxlen=3, layers=2, rr=1)
recipe("Glockenspiel", "Pitched Percussion", "VCSL", r"Struck Idiophones/Glockenspiel/", maxlen=5, layers=2, rr=1)
recipe("Kalimba", "Pitched Percussion", "VCSL", r"Plucked Idiophones/Kalimba, Kenya/", maxlen=5, layers=2, rr=1)
recipe("Balafon", "Pitched Percussion", "VCSL", r"Struck Idiophones/Balafon/", maxlen=3, layers=2, rr=1)
# Bells
recipe("Tubular Bells", "Bells", "VCSL", r"Tubular Bells 1/", maxlen=10, layers=2, rr=1, inharmonic=True)
recipe("Hand Chimes", "Bells", "VCSL", r"Hand Chimes/", maxlen=8, layers=1, rr=1, inharmonic=True)
recipe("Wine Glasses", "Bells", "VCSL", r"Wine Glasses/", loop=True, maxlen=6, layers=1, rr=1)
recipe("Hand Bells", "Bells", "VCSL", r"Hand Bells, Nepalese/", maxlen=8, layers=1, rr=1, detect=True, inharmonic=True)
# Brass
recipe("Trumpet", "Brass", "VSCO", r"Brass/Trumpet/sus/", loop=True, maxlen=6, layers=2, rr=1)
recipe("French Horn", "Brass", "VSCO", r"Brass/F Horn/sus/", loop=True, maxlen=6, layers=3, rr=1)
recipe("Trombone", "Brass", "VSCO", r"Brass/Tenor Trombone/sus/", loop=True, maxlen=6, layers=3, rr=1)
recipe("Tuba", "Brass", "VSCO", r"Brass/Tuba/sus/", loop=True, maxlen=6, layers=3, rr=1)
recipe("Trumpet Staccato", "Brass", "VSCO", r"Brass/Trumpet/stac/", maxlen=1.5, layers=3, rr=2)
recipe("Trombone Staccato", "Brass", "VSCO", r"Brass/Tenor Trombone/stac/", maxlen=1.5, layers=3, rr=2)
# Woodwinds (used by soft leads, pads and blends)
recipe("Flute", "Woodwinds", "VSCO", r"Woodwinds/Flute/.*(expvib|sus)", loop=True, maxlen=6, layers=2, rr=1)
recipe("Clarinet", "Woodwinds", "VSCO", r"Woodwinds/Clarinet/.*sus", loop=True, maxlen=6, layers=2, rr=1)
recipe("Oboe", "Woodwinds", "VSCO", r"Woodwinds/Oboe/.*(Sus|sus|Vib|vib)", loop=True, maxlen=6, layers=2, rr=1)
recipe("Bassoon", "Woodwinds", "VSCO", r"Woodwinds/Bassoon/.*(Sus|sus)", loop=True, maxlen=6, layers=2, rr=1)
# Guitars
recipe("Acoustic Guitar", "AC Guitars", "SHINY", r"Samples/acoustic/.*_vl\d", maxlen=6, layers=4, rr=2)
recipe("Electric Guitar Clean", "EL Guitars", "SHINY", r"Samples/electric/.*_vl\d", maxlen=6, layers=4, rr=2)
recipe("Emily Guitar", "EL Guitars", "EMILY", r"notes/", maxlen=6, layers=3, rr=2)
recipe("Bass Black", "Bass Guitars", "BLUE", r"Samples/darkblack/reg/", exclude=None, maxlen=5, layers=3, rr=2)
recipe("Bass Blue", "Bass Guitars", "BLUE", r"Samples/babyblue/reg/", exclude=None, maxlen=5, layers=3, rr=2)
recipe("Growly Bass", "Bass Guitars", "GROWLY", r"^sustain/", exclude=None, maxlen=5, layers=3, rr=2)
recipe("Fashion Bass", "Bass Guitars", "FASHION", r"^notes/", exclude=None, maxlen=5, layers=3, rr=2)


# ---------------------------------------------------------------- source access
class Source:
    def __init__(self, root, key):
        kind, sub, credit = SOURCES[key]
        self.kind, self.path, self.credit = kind, os.path.join(root, sub), credit
        self._files = None

    def files(self):
        if self._files is None:
            if self.kind == "git":
                out = subprocess.run(["git", "-C", self.path, "ls-tree", "-r", "--name-only", "HEAD"],
                                     capture_output=True, text=True, check=True).stdout
                self._files = [f for f in out.splitlines() if f.lower().endswith((".wav", ".flac"))]
            else:
                fs = []
                for d, _, names in os.walk(self.path):
                    for n in names:
                        if n.lower().endswith((".wav", ".flac")):
                            fs.append(os.path.relpath(os.path.join(d, n), self.path))
                self._files = sorted(fs)
        return self._files

    def read(self, rel):
        if self.kind == "git":
            data = subprocess.run(["git", "-C", self.path, "cat-file", "blob", "HEAD:" + rel],
                                  capture_output=True, check=True).stdout
            x, sr = sf.read(io.BytesIO(data), dtype="float32", always_2d=True)
        else:
            x, sr = sf.read(os.path.join(self.path, rel), dtype="float32", always_2d=True)
        return x, sr


# ---------------------------------------------------------------- name parsing
def parse_note(fname):
    base = os.path.splitext(os.path.basename(fname))[0]
    m = None
    for mm in NOTE_RE_UP.finditer(base):
        m = mm
        break
    if m:
        n, acc, octv = m.group(1), m.group(2), int(m.group(3))
        semis = NAMES[n] + (1 if acc in ("#", "s") else -1 if acc == "b" else 0)
        return 12 * (octv + 1) + semis
    m = NOTE_RE_LO.search(base + "_")
    if m:
        n, acc, octv = m.group(1).upper(), m.group(2), int(m.group(3))
        return 12 * (octv + 1) + NAMES[n] + (1 if acc == "#" else -1 if acc == "b" else 0)
    m = re.search(r"(?:^|_)(\d{2,3})(?:_|$)", base)   # numeric MIDI (e.g. jRhodes A_029__F1)
    if m and 12 <= int(m.group(1)) <= 120:
        return int(m.group(1))
    return None


def parse_dyn(fname):
    base = os.path.splitext(os.path.basename(fname))[0]
    toks = re.split(r"[_\-\s]", base)
    for t in toks:
        tl = t.lower()
        m = re.fullmatch(r"(?:vl|v|dyn|vel)(\d+)", tl)
        if m:
            return int(m.group(1)) * 10
        m = re.fullmatch(r"(ppp|pp|p|mp|mf|f|ff|fff)(\d?)", tl)
        if m:
            return DYN_WORDS[m.group(1)] * 10
        if tl in DYN_WORDS:
            return DYN_WORDS[tl] * 10
    m = re.search(r"__[A-G]#?\d_(\d)$", base)   # jRhodes: velocity layer suffix
    if m:
        return int(m.group(1)) * 10
    return 0


def parse_rr(fname):
    base = os.path.splitext(os.path.basename(fname))[0].lower()
    m = re.search(r"rr(\d+)", base) or re.search(r"_r(\d+)(?:_|$)", base)
    if m:
        return int(m.group(1))
    m = re.search(r"_(\d)(?:_[a-z]+)?$", base)
    return int(m.group(1)) if m else 1


# ---------------------------------------------------------------- analysis
def detect_pitch(x, sr):
    """YIN-style f0 on the steady part; returns MIDI note (float) or None."""
    m = x.mean(axis=1) if x.ndim == 2 else x
    on = onset(m)
    seg = m[on + int(0.12 * sr): on + int(0.52 * sr)]
    if len(seg) < 2048:
        seg = m[on: on + int(0.4 * sr)]
    if len(seg) < 1024:
        return None
    seg = seg - seg.mean()
    W = len(seg) // 2
    taumax = min(W - 1, int(sr / 25))
    d = np.zeros(taumax)
    for tau in range(1, taumax):
        diff = seg[:W] - seg[tau:tau + W]
        d[tau] = np.dot(diff, diff)
    cmnd = np.ones(taumax)
    cs = np.cumsum(d[1:])
    cmnd[1:] = d[1:] * np.arange(1, taumax) / np.maximum(cs, 1e-12)
    taumin = int(sr / 4500)
    for tau in range(max(2, taumin), taumax - 1):
        if cmnd[tau] < 0.15 and cmnd[tau] <= cmnd[tau + 1]:
            a, b, c = cmnd[tau - 1], cmnd[tau], cmnd[tau + 1]
            den = a - 2 * b + c
            t = tau + (0.5 * (a - c) / den if abs(den) > 1e-12 else 0.0)
            return 69 + 12 * math.log2(sr / t / 440.0)
    tau = int(np.argmin(cmnd[taumin:])) + taumin
    if cmnd[tau] < 0.4:
        return 69 + 12 * math.log2(sr / tau / 440.0)
    return None


def onset(m, thr_db=-40.0):
    env = np.abs(m)
    pk = env.max() + 1e-12
    idx = np.nonzero(env > pk * 10 ** (thr_db / 20))[0]
    return int(idx[0]) if len(idx) else 0


def envelope_db(m, sr, hop=480):
    n = len(m) // hop
    if n < 1:
        return np.array([-120.0])
    fr = m[: n * hop].reshape(n, hop)
    return 20 * np.log10(np.sqrt((fr ** 2).mean(axis=1)) + 1e-9)


def find_loop(x, sr, period, start_min, end_max):
    """Loop points in the sustain: lengths are multiples of the period, ends chosen by correlation."""
    m = x.mean(axis=1)
    if end_max - start_min < int(0.5 * sr):
        return None
    win = 1024
    best = None
    target_len = int(0.9 * sr)
    k = max(1, round(target_len / period))
    for kk in (k - 2, k - 1, k, k + 1, k + 2):
        if kk < 1:
            continue
        L = int(round(kk * period))
        for e in range(end_max - win, max(start_min + L + win, end_max - int(0.6 * sr)), -max(1, int(period / 4))):
            s = e - L
            if s < start_min + win:
                break
            a = m[e - win: e]
            b = m[s - win: s]
            na, nb = np.linalg.norm(a), np.linalg.norm(b)
            if na < 1e-6 or nb < 1e-6:
                continue
            c = float(np.dot(a, b) / (na * nb)) - abs(math.log(na / nb)) * 0.5
            if best is None or c > best[0]:
                best = (c, s, e)
    return best


def process(x, sr, root, loop, maxlen, rel_ms, attack_ms, mono):
    if sr != SR:
        g = math.gcd(sr, SR)
        x = resample_poly(x, SR // g, sr // g, axis=0).astype(np.float32)
    if mono or x.shape[1] == 1:
        x = x.mean(axis=1, keepdims=True)
    m = x.mean(axis=1)
    on = max(0, onset(m, -45.0) - int(attack_ms * 1e-3 * SR))
    x = x[on:]
    m = m[on:]
    # remove DC
    x = x - x[: min(len(x), SR)].mean(axis=0, keepdims=True) * 0.0
    loop_pts = None
    if loop:
        hz = 440 * 2 ** ((root - 69) / 12)
        period = SR / hz
        end_max = min(len(x) - int(0.05 * SR), int(maxlen * SR))
        env = envelope_db(m, SR)
        # the sustain: after the attack, before the level falls
        start_min = int(0.35 * SR)
        best = find_loop(x, SR, period, start_min, end_max)
        if best:
            _, s, e = best
            xf = int(min(0.12 * SR, (e - s) / 3))
            t = np.linspace(0, 1, xf, dtype=np.float32)[:, None]
            fo, fi = np.cos(t * math.pi / 2), np.sin(t * math.pi / 2)
            x = x.copy()
            x[e - xf: e] = x[e - xf: e] * fo + x[s - xf: s] * fi
            x = x[: e]
            loop_pts = (s, e - 1)
    if loop_pts is None:
        # cut where the note has decayed below -60 dB of its peak (or at maxlen), then fade
        env = envelope_db(m, SR)
        pk = env.max()
        below = np.nonzero(env < pk - 60)[0]
        after = below[below > int(0.2 * SR / 480)]
        cut = min(len(x), int(maxlen * SR), (int(after[0]) * 480 if len(after) else len(x)))
        x = x[:cut].copy()
        fl = min(len(x) // 3, int(rel_ms * 1e-3 * SR))
        if fl > 8:
            x[-fl:] *= np.cos(np.linspace(0, math.pi / 2, fl, dtype=np.float32))[:, None]
    # click-free start
    fi = min(32, len(x))
    x[:fi] *= np.linspace(0, 1, fi, dtype=np.float32)[:, None]
    return x, loop_pts


def body_rms(x):
    seg = x[: int(0.5 * SR)]
    return float(np.sqrt((seg ** 2).mean()) + 1e-9)


# ---------------------------------------------------------------- one instrument
def build_one(args):
    rec, src_root, out_dir, lite = args
    src = Source(src_root, rec["source"])
    inc = re.compile(rec["include"])
    exc = re.compile(rec["exclude"]) if rec["exclude"] else None
    files = [f for f in src.files() if inc.search(f) and not (exc and exc.search(f))]
    if not files:
        return rec["name"], None, "no files matched"
    items = []
    for f in files:
        items.append(dict(path=f, note=None if rec["detect"] else parse_note(f), dyn=parse_dyn(f), rr=parse_rr(f)))
    # read audio (needed for pitch checks)
    audio = {}
    for it in items:
        try:
            audio[it["path"]] = src.read(it["path"])
        except Exception as e:  # noqa: BLE001
            print("   skip", it["path"], e, file=sys.stderr)
    items = [it for it in items if it["path"] in audio]
    # pitch: detect, and fix the naming's octave convention by majority vote
    offsets = []
    for it in items:
        x, sr = audio[it["path"]]
        p = detect_pitch(x, sr)
        it["detected"] = p
        if it["note"] is not None and p is not None:
            d = p - it["note"]
            oc = round(d / 12)
            if abs(d - 12 * oc) < 0.7:
                offsets.append(oc)
    shift = 12 * max(set(offsets), key=offsets.count) if offsets else 0
    if rec["octave"] is not None:
        shift = 12 * rec["octave"]
    for it in items:
        if it["note"] is None:
            it["note"] = round(it["detected"]) if it["detected"] is not None else None
        else:
            it["note"] += shift
    items = [it for it in items if it["note"] is not None and 12 <= it["note"] <= 120]
    if not items:
        return rec["name"], None, "no pitched files"
    # choose dynamics layers and takes
    dyns = sorted(set(it["dyn"] for it in items))
    nl = 2 if lite else rec["layers"]
    nl = min(nl, rec["layers"], len(dyns))
    keep_d = [dyns[round(i * (len(dyns) - 1) / max(1, nl - 1))] for i in range(nl)] if nl > 1 else [dyns[-1] if len(dyns) == 1 else dyns[len(dyns) * 2 // 3]]
    keep_d = sorted(set(keep_d))
    nrr = 1 if lite else rec["rr"]
    roots = sorted(set(it["note"] for it in items))
    step = rec["step"] * (2 if lite and len(roots) > 12 else 1)
    roots = roots[::step]
    chosen = []
    for r in roots:
        for d in keep_d:
            cand = sorted([it for it in items if it["note"] == r and it["dyn"] == d], key=lambda i: i["rr"])
            if not cand:   # nearest available dynamic for this note
                cand2 = [it for it in items if it["note"] == r]
                if not cand2:
                    continue
                dd = min(set(i["dyn"] for i in cand2), key=lambda q: abs(q - d))
                cand = sorted([it for it in cand2 if it["dyn"] == dd], key=lambda i: i["rr"])
            seen = set()
            for it in cand:
                if it["path"] in seen:
                    continue
                seen.add(it["path"])
                chosen.append(dict(it, layer=keep_d.index(d)))
                if len(seen) >= nrr:
                    break
    # process
    zones = []
    for it in chosen:
        x, sr = audio[it["path"]]
        maxlen = rec["maxlen"] * (0.5 if lite else 1.0)
        y, lp = process(x, sr, it["note"], rec["loop"], max(1.0, maxlen), rec["rel_ms"], rec["attack_ms"], mono=lite)
        if len(y) < 256:
            continue
        cents = 0.0
        # tune each sample from its detected pitch: harmonic instruments, above 55 Hz (reliable detection)
        if (not rec["inharmonic"] and it["note"] >= 33 and it.get("detected") is not None
                and abs(it["detected"] - it["note"]) < 0.5):
            cents = round((it["note"] - it["detected"]) * 100, 1)   # tune each sample to pitch
            if abs(cents) < 3:
                cents = 0.0
        zones.append(dict(note=it["note"], layer=it["layer"], rr=it["rr"], audio=y, loop=lp, tune=cents))
    if not zones:
        return rec["name"], None, "nothing usable"
    # level: one gain for the whole instrument (keeps the dynamics), loudest layer body at -15 dBFS RMS,
    # peaks no higher than -1 dBFS
    top = max(z["layer"] for z in zones)
    ref = np.median([body_rms(z["audio"]) for z in zones if z["layer"] == top])
    g = 10 ** (-15 / 20) / ref * 10 ** (rec["gain_db"] / 20)
    peak = max(float(np.abs(z["audio"]).max()) for z in zones) * g
    if peak > 10 ** (-1 / 20):
        g *= 10 ** (-1 / 20) / peak
    # write
    cat_dir = os.path.join(out_dir, rec["category"])
    inst_dir = os.path.join(cat_dir, rec["name"])
    os.makedirs(inst_dir, exist_ok=True)
    roots = sorted(set(z["note"] for z in zones))
    nlay = len(set(z["layer"] for z in zones))
    lines = [f"// {rec['name']} - Blenda sample instrument", f"// Source: {src.credit}",
             "// Tuning: as recorded (bell-like overtones)" if rec["inharmonic"] else "// Tuning: each sample tuned to pitch",
             "// Edited for Blenda (trimmed, looped, levelled); remains CC0.", "<control>",
             f"default_path={rec['name']}/", "<global>", "ampeg_release=0.3", ""]
    for z in sorted(zones, key=lambda q: (q["note"], q["layer"], q["rr"])):
        i = roots.index(z["note"])
        lo = 0 if i == 0 else (roots[i - 1] + z["note"]) // 2 + 1
        hi = 127 if i == len(roots) - 1 else (z["note"] + roots[i + 1]) // 2
        lay = sorted(set(q["layer"] for q in zones if q["note"] == z["note"]))
        li = lay.index(z["layer"])
        lovel = 1 + (127 * li) // len(lay)
        hivel = (127 * (li + 1)) // len(lay)
        takes = sorted(set(q["rr"] for q in zones if q["note"] == z["note"] and q["layer"] == z["layer"]))
        fname = f"{z['note']:03d}_L{z['layer'] + 1}_R{takes.index(z['rr']) + 1}.flac"
        sf.write(os.path.join(inst_dir, fname), np.clip(z["audio"] * g, -1, 1), SR, subtype="PCM_16")
        reg = [f"<region> sample={fname} pitch_keycenter={z['note']} lokey={lo} hikey={hi} lovel={lovel} hivel={hivel}"]
        if z["tune"]:
            reg.append(f" tune={z['tune']:g}")
        if len(takes) > 1:
            reg.append(f" seq_length={len(takes)} seq_position={takes.index(z['rr']) + 1}")
        if z["loop"]:
            reg.append(f" loop_mode=loop_continuous loop_start={z['loop'][0]} loop_end={z['loop'][1]}")
        lines.append("".join(reg))
    with open(os.path.join(cat_dir, rec["name"] + ".sfz"), "w") as fh:
        fh.write("\n".join(lines) + "\n")
    size = sum(os.path.getsize(os.path.join(inst_dir, f)) for f in os.listdir(inst_dir))
    info = dict(name=rec["name"], category=rec["category"], credit=src.credit, zones=len(zones), roots=len(roots),
                layers=nlay, looped=sum(1 for z in zones if z["loop"]), mb=round(size / 1e6, 1),
                lowest=roots[0], highest=roots[-1])
    return rec["name"], info, None


# ---------------------------------------------------------------- drum and percussion kits
# (key, source, include regex, maxlen, pan). Multi-mic kits: files with the same name in sibling mic folders
# are mixed into one stereo hit (close mics centred or panned, overheads stereo).
RB = "Samples/"
KITS = [
    ("Rusty Kit", "Percussion", [
        (35, "RUSTY", RB + "kick_24_nodamp/kick/", 2.5, 0.0), (36, "RUSTY", RB + "kick_24/kick/", 2.5, 0.0),
        (37, "RUSTY", RB + "snare_14/rc/", 1.5, 0.0), (38, "RUSTY", RB + "snare_14/center/", 2.0, 0.0),
        (39, "VCSL", r"Struck Idiophones/Claps/Clap", 1.5, 0.0), (40, "RUSTY", RB + "snare_14/rimshot/", 2.0, 0.0),
        (41, "RUSTY", RB + "tom_22/center/", 3.0, -0.45), (43, "RUSTY", RB + "tom_18/center/", 3.0, -0.25),
        (45, "RUSTY", RB + "tom_15/center/", 3.0, 0.15), (47, "RUSTY", RB + "tom_14/center/", 3.0, 0.35),
        (42, "RUSTY", RB + "hihat_14/cl/", 1.0, 0.3), (44, "RUSTY", RB + "hihat_14/chik/", 1.0, 0.3),
        (46, "RUSTY", RB + "hihat_14/open/", 3.0, 0.3), (49, "RUSTY", RB + "crash_17/cr/", 6.0, -0.35),
        (51, "RUSTY", RB + "ride_22/rd/", 6.0, 0.4), (52, "RUSTY", RB + "china_18/cn/", 6.0, -0.5),
        (53, "RUSTY", RB + "ride_22/bl/", 6.0, 0.4), (55, "RUSTY", RB + "crash_sizzle_17/cr/", 6.0, 0.5),
        (57, "RUSTY", RB + "stack_3_layer/ed/", 3.0, -0.2), (59, "RUSTY", RB + "ride_sizzle_19/rd/", 6.0, 0.45),
    ]),
    ("Rusty Brushes", "Percussion", [
        (36, "RUSTY", RB + "kick_24/kick/", 2.5, 0.0), (38, "RUSTY", RB + "snare_14/brush/", 2.0, 0.0),
        (40, "RUSTY", RB + "snare_14/bstir/", 2.0, 0.0), (41, "RUSTY", RB + "tom_18/brush/", 3.0, -0.3),
        (45, "RUSTY", RB + "tom_14/brush/", 3.0, 0.3), (42, "RUSTY", RB + "hihat_14/cl_brush/", 1.0, 0.3),
        (46, "RUSTY", RB + "hihat_14/open_brush/", 3.0, 0.3), (49, "RUSTY", RB + "crash_17/brush/", 6.0, -0.35),
        (51, "RUSTY", RB + "ride_22/brush/", 6.0, 0.4),
    ]),
    ("World Percussion", "Percussion", [
        (60, "VCSL", r"Bongos/BongoH_Hit1", 1.5, 0.3), (61, "VCSL", r"Bongos/BongoL_Hit1", 1.5, 0.2),
        (62, "VCSL", r"Conga/Conga_HitFM", 1.5, -0.1), (63, "VCSL", r"Conga/Conga_HitN", 1.5, -0.1),
        (64, "VCSL", r"Conga/Tumba_HitN", 1.8, -0.3), (65, "VCSL", r"Conga/Quinto_HitN", 1.5, 0.1),
        (66, "VCSL", r"Darbuka/Darbuka_1_hit", 1.5, 0.0), (67, "VCSL", r"Agogo Bells/Agogo_High", 2.0, 0.35),
        (68, "VCSL", r"Agogo Bells/Agogo_Low", 2.0, 0.25), (69, "VCSL", r"Cabasa/Cabasa1_Hit", 1.0, 0.4),
        (70, "VCSL", r"Shaker, Small/Mid_ShakerDouble_Down", 1.0, 0.45), (71, "VCSL", r"Guiro/Guiro_Hit", 1.0, -0.3),
        (72, "VCSL", r"Guiro/Guiro_Med", 2.0, -0.3), (73, "VCSL", r"Claves/Claves1_Hit", 1.0, 0.3),
        (74, "VCSL", r"Woodblock/wood_click_(pp|mp|f|ff)\.", 1.0, -0.2), (75, "VCSL", r"Cowbells/Cowbell1_Normal", 1.5, 0.2),
        (76, "VCSL", r"Tambourine 1/Tamb1_Hit", 1.5, 0.4), (77, "VCSL", r"Triangles/Triangle1_Hit_", 4.0, 0.5),
        (78, "VCSL", r"Triangles/Triangle1_HitM_", 1.0, 0.5), (79, "VCSL", r"Cajon/Cajon_hit1", 1.5, 0.0),
        (80, "VCSL", r"Cajon/Cajon_hit2", 1.5, 0.0), (81, "VCSL", r"Frame Drum/HDrumL_Hit_", 2.0, -0.2),
        (82, "VCSL", r"Sleigh Bells/Sleighbells_Hit", 2.0, 0.4), (83, "VCSL", r"Vibraslap/", 2.0, -0.3),
        (84, "VCSL", r"Finger Cymbals/", 3.0, 0.3),
    ]),
    ("Orchestral Percussion", "Percussion", [
        (36, "VCSL", r"Bass Drum 1/BDrumNew_hit", 4.0, 0.0), (38, "VCSL", r"Snare Drum, Modern 1/Snare2_HitSN", 2.0, 0.0),
        (40, "VCSL", r"Snare Drum, Modern 1/Snare2_rollSN", 4.0, 0.0), (49, "VCSL", r"Clash Cymbals 1/", 7.0, -0.2),
        (52, "VCSL", r"Gong 1/gong_", 10.0, 0.0), (77, "VCSL", r"Triangles/Triangle1_Hit_", 4.0, 0.4),
        (82, "VCSL", r"Sleigh Bells/Sleighbells_Hit", 2.0, 0.3),
        (41, "VCSL", r"Timpani 2/Hit/Timpani1A_hit", 5.0, -0.3), (43, "VCSL", r"Timpani 2/Hit/Timpani1B_hit", 5.0, -0.1),
        (45, "VCSL", r"Timpani 2/Hit/Timpani1C_hit", 5.0, 0.1), (47, "VCSL", r"Timpani 2/Hit/Timpani1D_hit", 5.0, 0.3),
    ]),
]


def build_kit(args):
    (name, category, entries), src_root, out_dir, lite = args
    srcs = {}
    zones = []
    for key, skey, inc, maxlen, pan in entries:
        src = srcs.setdefault(skey, Source(src_root, skey))
        rx = re.compile(inc)
        files = [f for f in src.files() if rx.search(f)]
        if not files:
            print(f"   {name}: nothing for key {key} ({inc})", file=sys.stderr)
            continue
        # group by take: multi-mic folders share file names
        hits = {}
        for f in files:
            hits.setdefault(os.path.basename(f), []).append(f)
        items = [dict(name=b, paths=ps, dyn=parse_dyn(b), rr=parse_rr(b)) for b, ps in hits.items()]
        dyns = sorted(set(i["dyn"] for i in items))
        nl = min(2 if lite else 4, len(dyns))
        keep = sorted(set(dyns[round(i * (len(dyns) - 1) / max(1, nl - 1))] for i in range(nl))) if nl > 1 else [dyns[-1]]
        nrr = 1 if lite else 3
        gl, gr = math.sqrt(0.5 * (1 - pan)) * 1.414, math.sqrt(0.5 * (1 + pan)) * 1.414
        for li, d in enumerate(keep):
            takes = sorted([i for i in items if i["dyn"] == d], key=lambda i: (i["rr"], i["name"]))[:nrr]
            for ti, it in enumerate(takes):
                mix = None
                for pth in it["paths"]:
                    x, sr = src.read(pth)
                    if sr != SR:
                        g = math.gcd(sr, SR)
                        x = resample_poly(x, SR // g, sr // g, axis=0).astype(np.float32)
                    mic = pth.split("/")[-2]
                    if x.shape[1] == 1:   # close mic: panned to the drum's place
                        w = 0.5 if mic == "sn" and "kick" in pth else 1.0
                        y = np.concatenate([x * gl * w, x * gr * w], axis=1)
                    else:                 # overheads / stereo
                        y = x[:, :2] * (0.8 if mic == "oh" else 1.0)
                    if mix is None:
                        mix = y
                    else:
                        n = max(len(mix), len(y))
                        mix = np.pad(mix, ((0, n - len(mix)), (0, 0))) + np.pad(y, ((0, n - len(y)), (0, 0)))
                z, _ = process(mix, SR, key, False, maxlen * (0.6 if lite else 1.0), 120, 1, mono=lite)
                zones.append(dict(key=key, layer=li, nl=len(keep), take=ti, ntakes=len(takes), audio=z))
    if not zones:
        return name, None, "no hits"
    # one gain for the kit: loudest hits peak at -1 dBFS
    peak = max(float(np.abs(z["audio"]).max()) for z in zones)
    g = 10 ** (-1 / 20) / peak
    cat_dir = os.path.join(out_dir, category)
    inst_dir = os.path.join(cat_dir, name)
    os.makedirs(inst_dir, exist_ok=True)
    credits = sorted(set(s.credit for s in srcs.values()))
    lines = [f"// {name} - Blenda drum kit (General MIDI note layout)", "// Source: " + "; ".join(credits),
             "// Edited for Blenda (mic mixes, trimmed, levelled); remains CC0.", "<control>", f"default_path={name}/",
             "<global>", "ampeg_release=0.5", ""]
    for z in sorted(zones, key=lambda q: (q["key"], q["layer"], q["take"])):
        fname = f"{z['key']:03d}_L{z['layer'] + 1}_R{z['take'] + 1}.flac"
        sf.write(os.path.join(inst_dir, fname), np.clip(z["audio"] * g, -1, 1), SR, subtype="PCM_16")
        lovel = 1 + (127 * z["layer"]) // z["nl"]
        hivel = (127 * (z["layer"] + 1)) // z["nl"]
        reg = f"<region> sample={fname} key={z['key']} lovel={lovel} hivel={hivel}"
        if z["ntakes"] > 1:
            reg += f" seq_length={z['ntakes']} seq_position={z['take'] + 1}"
        lines.append(reg)
    with open(os.path.join(cat_dir, name + ".sfz"), "w") as fh:
        fh.write("\n".join(lines) + "\n")
    size = sum(os.path.getsize(os.path.join(inst_dir, f)) for f in os.listdir(inst_dir))
    keys = sorted(set(z["key"] for z in zones))
    return name, dict(name=name, category=category, credit="; ".join(credits), zones=len(zones), roots=len(keys),
                      layers=max(z["nl"] for z in zones), looped=0, mb=round(size / 1e6, 1), lowest=keys[0],
                      highest=keys[-1]), None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sources")
    ap.add_argument("out")
    ap.add_argument("--lite", action="store_true")
    ap.add_argument("--only", default="")
    ap.add_argument("--jobs", type=int, default=2)
    a = ap.parse_args()
    only = set(s.strip() for s in a.only.split(",") if s.strip())
    recs = [r for r in R if not only or r["name"] in only]
    kits = [k for k in KITS if not only or k[0] in only]
    os.makedirs(a.out, exist_ok=True)
    results = []
    with ProcessPoolExecutor(a.jobs) as ex:
        for name, info, err in ex.map(build_one, [(r, a.sources, a.out, a.lite) for r in recs]):
            if err:
                print(f"!! {name}: {err}")
            else:
                print(f"ok {name:24s} {info['zones']:4d} zones, {info['roots']:3d} notes "
                      f"{info['lowest']}-{info['highest']}, {info['layers']} layers, {info['looped']} looped, {info['mb']} MB")
                results.append(info)
        for name, info, err in ex.map(build_kit, [(k, a.sources, a.out, a.lite) for k in kits]):
            if err:
                print(f"!! {name}: {err}")
            else:
                print(f"ok {name:24s} {info['zones']:4d} hits, {info['roots']:3d} keys, {info['mb']} MB")
                results.append(info)
    # merge with an existing index (for --only rebuilds)
    idx_path = os.path.join(a.out, "library.json")
    old = []
    if os.path.exists(idx_path):
        with open(idx_path) as fh:
            old = [o for o in json.load(fh) if o["name"] not in {r["name"] for r in results}]
    allr = sorted(old + results, key=lambda r: (r["category"], r["name"]))
    with open(idx_path, "w") as fh:
        json.dump(allr, fh, indent=1)
    credits = ["# Blenda sample library credits", "",
               "Every recording in this library is public domain (CC0 1.0). Blenda's edits (trimming, loop points, "
               "levels) are also released as CC0. Thank you to the original authors:", ""]
    for c in sorted(set(r["credit"] for r in allr)):
        credits.append(f"- {c}")
    credits += ["", "| Instrument | Category | Source |", "|---|---|---|"]
    credits += [f"| {r['name']} | {r['category']} | {r['credit']} |" for r in allr]
    with open(os.path.join(a.out, "CREDITS.md"), "w") as fh:
        fh.write("\n".join(credits) + "\n")


if __name__ == "__main__":
    main()

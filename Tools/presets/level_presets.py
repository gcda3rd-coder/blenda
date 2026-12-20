# SPDX-License-Identifier: AGPL-3.0-or-later
# Renders every preset with its category's phrase, reports problems, and sets master volume so all presets
# play at the same loudness (loudest 400 ms at TARGET dB). Writes the level back into each preset.
#   python3 Tools/presets/level_presets.py <presets_dir> <library_dir> <renderer> [--check-only]
import glob, json, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

TARGET = -14.0
presets_dir, lib, renderer = sys.argv[1:4]
check_only = "--check-only" in sys.argv


def measure(path, phrase):
    r = subprocess.run([renderer, "-", "--library", lib, "--preset", path, "--phrase", phrase, "--measure"],
                       capture_output=True, text=True, timeout=600)
    warn = [l for l in r.stderr.splitlines() if l.strip()]
    m = re.search(r"loudness (-?[\d.]+) dB\s+peak (-?[\d.]+) dB", r.stdout)
    if not m:
        return None, None, warn + [f"renderer failed: {r.stdout[-200:]} {r.stderr[-200:]}"]
    return float(m.group(1)), float(m.group(2)), warn


def level(path):
    d = json.load(open(path))
    phrase = d.get("phrase", "chords")
    notes = []
    for it in range(8):
        loud, peak, warn = measure(path, phrase)
        if loud is None or warn:
            return path, None, None, warn
        if check_only:
            return path, loud, peak, []
        if loud < -60:
            return path, loud, peak, ["silent"]
        cur = d["params"].get("master.volume", 0.0)
        want = cur + (TARGET - loud)
        if peak > -1.0 and want >= cur:
            want = cur - 1.5   # peaky sound already at the limiter: keep its transients, accept less loudness
        if abs(want - cur) < 0.3:
            break
        if want > 6.0:          # master maxed out: raise every playing layer instead
            extra = want - 6.0
            moved = False
            for n in range(1, 5):
                if d["params"].get(f"l{n}.on", 1 if n == 1 else 0):
                    v = d["params"].get(f"l{n}.volume", -6.0)
                    nv = round(min(6.0, v + extra), 2)
                    moved = moved or nv != v
                    d["params"][f"l{n}.volume"] = nv
            if not moved and cur >= 6.0:
                break
            want = 6.0
        d["params"]["master.volume"] = round(max(-60.0, want), 2)
        json.dump(d, open(path, "w"), indent=1)
    return path, loud, peak, notes


files = sorted(glob.glob(os.path.join(presets_dir, "*", "*.json")))
problems = 0
rows = []
with ThreadPoolExecutor(2) as ex:
    for path, loud, peak, warn in ex.map(level, files):
        name = os.path.relpath(path, presets_dir)[:-5]
        if warn or loud is None:
            problems += 1
            print(f"!! {name}: {'; '.join(warn)}")
            continue
        rows.append((name, loud, peak))
        if peak > -0.5 or abs(loud - TARGET) > 1.5 and not check_only:
            print(f"?? {name}: loudness {loud:.1f} dB, peak {peak:.1f} dB")
print(f"{len(rows)} presets measured, {problems} with problems")
if rows:
    ls = sorted(r[1] for r in rows)
    print(f"loudness: min {ls[0]:.1f}, median {ls[len(ls) // 2]:.1f}, max {ls[-1]:.1f} dB")

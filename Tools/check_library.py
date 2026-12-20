# SPDX-License-Identifier: AGPL-3.0-or-later
# Checks a built library: every zone in tune (detected pitch vs key centre + tune), loop seams smooth,
# no clipping. python3 Tools/check_library.py <library_dir> [instrument ...]
import glob, os, re, sys
import numpy as np, soundfile as sf
sys.path.insert(0, os.path.dirname(__file__))
from build_library import detect_pitch

lib = sys.argv[1]
want = set(sys.argv[2:])
bad = 0
for sfz in sorted(glob.glob(os.path.join(lib, "*", "*.sfz"))):
    name = os.path.splitext(os.path.basename(sfz))[0]
    if want and name not in want:
        continue
    if "drum kit" in open(sfz).readline():
        print(f"kit {name}")
        continue
    errs, seams, n = [], [], 0
    for line in open(sfz):
        if not line.startswith("<region>"):
            continue
        kv = dict(re.findall(r"(\w+)=(\S+)", line))
        x, sr = sf.read(os.path.join(os.path.dirname(sfz), name, kv["sample"]), always_2d=True)
        n += 1
        p = detect_pitch(x, sr)
        target = int(kv["pitch_keycenter"]) - float(kv.get("tune", 0)) / 100
        if p is not None:
            d = (p - target) * 100
            d -= 1200 * round(d / 1200)   # octave errors of the detector are not tuning errors
            errs.append(abs(d))
        if "loop_start" in kv:
            s, e = int(kv["loop_start"]), int(kv["loop_end"])
            m = x.mean(axis=1)
            # jump at the seam vs typical sample-to-sample change around it
            jump = abs(m[s] - m[e])   # playback goes ...e, s, s+1...: this step should look like any other
            typ = np.median(np.abs(np.diff(m[s:s + 2000]))) + 1e-9
            seams.append(jump / typ)
        if np.abs(x).max() >= 0.999:
            print(f"   clip: {kv['sample']}")
    e = np.array(errs) if errs else np.array([0.0])
    info = "Tuning: as recorded" in open(sfz).read(400)
    flag = "inf" if info else "OK " if np.percentile(e, 90) < 15 and (not seams or max(seams) < 8) else "?? "
    bad += flag == "?? "
    print(f"{flag}{name:24s} {n:4d} zones  pitch err median {np.median(e):5.1f} c, 90% {np.percentile(e, 90):5.1f} c"
          + (f"  loop seam worst {max(seams):4.1f}x typical step" if seams else ""))
print("instruments needing attention:", bad)

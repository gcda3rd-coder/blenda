# SPDX-License-Identifier: AGPL-3.0-or-later
# Copies Blenda's core engine into the MPC plugin project (the SDK compiles the project's src/*.cpp),
# the light sample library and the factory presets into its Content/ folder, and writes presets/presets.json
# (one MPC preset file per Blenda sound, in category folders).
#   python3 MPC/sync_core.py [--library <light library dir>]
import argparse, glob, json, os, re, shutil

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PROJ = os.path.join(HERE, "Blenda")

ap = argparse.ArgumentParser()
ap.add_argument("--library", default="/home/claude/BlendaLibraryLite")
a = ap.parse_args()

# 1. core sources: include tree under src/blenda, .cpp files in src/, dr_flac beside src
src = os.path.join(PROJ, "src")
shutil.rmtree(os.path.join(src, "blenda"), ignore_errors=True)
shutil.copytree(os.path.join(ROOT, "Core", "include", "blenda"), os.path.join(src, "blenda"))
for f in glob.glob(os.path.join(src, "core_*.cpp")):
    os.remove(f)
for f in glob.glob(os.path.join(ROOT, "Core", "src", "*.cpp")):
    shutil.copy(f, os.path.join(src, "core_" + os.path.basename(f)))
os.makedirs(os.path.join(PROJ, "third_party"), exist_ok=True)
shutil.copy(os.path.join(ROOT, "Core", "third_party", "dr_flac.h"), os.path.join(PROJ, "third_party", "dr_flac.h"))

# 2. content: light library and preset JSON
content = os.path.join(PROJ, "Content")
shutil.rmtree(content, ignore_errors=True)
shutil.copytree(a.library, os.path.join(content, "Library"), ignore=shutil.ignore_patterns("library.json"))
shutil.copytree(os.path.join(ROOT, "Presets"), os.path.join(content, "Sounds"))

# 3. presets.json for the SDK: one MPC preset per sound, folders by category (no hyphens allowed in names)
order = ["Pianos", "Electric Pianos", "Keyboards", "Strings", "Pitched Percussion", "Bells", "Pads Slow", "Pads Bright",
         "Pads Warm", "Pads Moving", "Plucks", "Synth-Bass Sub", "Synth-Bass Drone", "Synth-Bass", "Classic Leads",
         "Hard Leads", "Soft Leads", "Oscillators", "AC Guitars", "EL Guitars", "Bass Guitars", "Choirs", "Brass", "FX",
         "Percussion"]
sounds = []
for cat in order:
    for f in sorted(glob.glob(os.path.join(ROOT, "Presets", cat, "*.json"))):
        d = json.load(open(f))
        sounds.append((cat, d["name"]))
# the first sound is the plugin's default: make it the concert grand
first = [s for s in sounds if s == ("Pianos", "Concert Steinway")]
sounds = first + [s for s in sounds if s not in first]
labels = [n for _, n in sounds]
dup = {n for n in labels if labels.count(n) > 1}
labels = [f"{n} ({c})" if n in dup else n for (c, n) in sounds]
with open(os.path.join(src, "sound_list.inc"), "w") as fh:   # the Sound menu, in this order, for the C++
    for (c, n), lab in zip(sounds, labels):
        fh.write(f'{{ {json.dumps(c)}, {json.dumps(n)}, {json.dumps(lab)} }},\n')
presets = []
for i, ((c, n), lab) in enumerate(zip(sounds, labels)):
    clean = lambda s: re.sub(r"[-/\\:*?\"<>|]", " ", s).strip()
    p = {"folder": clean(c), "name": clean(n), "values": {"sound": lab}}
    if i == 0:
        p["number"] = 0
    presets.append(p)
json.dump({"presets": presets}, open(os.path.join(PROJ, "presets", "presets.json"), "w"), indent=1)
print(f"synced core, {len(sounds)} sounds, library from {a.library}")

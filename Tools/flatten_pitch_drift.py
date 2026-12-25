# Blenda library: remove slow pitch drift (hard-pluck "bend-down", wandering intonation) from non-looped samples
# and put every note on its key. Fast vibrato (< ~0.4 s period) is kept. Looped samples get a fixed tune only.
import sys, re, os, numpy as np, soundfile as sf
from multiprocessing import Pool
exec(open('' + __import__('os').path.join(__import__('os').path.dirname(__file__), 'pitch_yin.py') + '').read().split("def measure")[0].split("from multiprocessing")[1].split("\n",1)[1])
HOP = 0.01
def track(x, sr, want):
    win = max(2048, int(3.2*sr/want)); n = int((len(x)-win)/(HOP*sr))
    out = np.full(max(n,0), np.nan); lvl = np.zeros(max(n,0))
    for i in range(n):
        seg = x[int(i*HOP*sr):int(i*HOP*sr)+win]; lvl[i] = np.mean(seg**2)
        if lvl[i] < 1e-7: continue
        f = yin_frame(seg, sr, want/1.5, want*1.5)
        if f: out[i] = 1200*np.log2(f/want)
    return out, lvl, win
def clean(c):
    ok = ~np.isnan(c)
    if ok.sum() < 5: return None
    med = np.copy(c)
    for i in np.where(ok)[0]:          # drop octave / fifth jumps: far from the local median
        lo, hi = max(0,i-15), i+16; m = np.nanmedian(c[lo:hi])
        if abs(c[i]-m) > 60: med[i] = np.nan
    return med
def smooth_fill(c, k):
    idx = np.arange(len(c)); ok = ~np.isnan(c)
    f = np.interp(idx, idx[ok], c[ok])            # holds the first / last value at the ends
    ker = np.ones(k)/k; pad = np.pad(f, (k//2, k-1-k//2), mode='edge')
    return np.convolve(pad, ker, mode='valid')
def flatten(path, key):
    x, sr = sf.read(path, always_2d=True); mono = x.mean(axis=1)
    want = 440*2**((key-69)/12)
    c, lvl, win = track(mono, sr, want)
    early = c[:int(2.0/HOP)]
    if len(early) < 20 or np.mean(~np.isnan(early)) < 0.5: return None, "unsure"
    c = clean(c)
    if c is None or np.mean(~np.isnan(c[:int(2.0/HOP)])) < 0.5: return None, "unsure"
    drift = smooth_fill(c, 41)                   # 0.4 s average: keeps vibrato, follows the slow slide
    # reference = where the note settles (0.8-2.0 s, or the later half of a short note); only the slide is removed,
    # the note's own tuning (the SFZ tune value) stays as it was
    lo, hi = int(0.8/HOP), int(2.0/HOP)
    ref_part = c[lo:hi] if np.sum(~np.isnan(c[lo:hi])) >= 20 else c[len(c)//2:]
    if np.sum(~np.isnan(ref_part)) < 10: return None, "unsure"
    ref = np.nanmedian(ref_part)
    drift = drift - ref
    if np.max(np.abs(drift[:hi])) < 8: return None, "steady"
    t_frames = (np.arange(len(drift))*HOP + win/(2*sr))
    tt = np.arange(len(mono))/sr
    cents = np.interp(tt, t_frames, drift)       # correction per sample
    rate = 2**(-cents/1200)                      # read slower where it is sharp
    pos = np.concatenate([[0], np.cumsum(rate[:-1])])
    pos = pos[pos < len(mono)-2]
    i0 = np.floor(pos).astype(int); fr = (pos-i0)[:,None]
    xm1 = x[np.maximum(i0-1,0)]; x0 = x[i0]; x1 = x[i0+1]; x2 = x[np.minimum(i0+2,len(x)-1)]
    y = x0 + 0.5*fr*(x1-xm1 + fr*(2*xm1-5*x0+4*x1-x2 + fr*(3*(x0-x1)+x2-xm1)))   # Catmull-Rom
    info = sf.info(path)
    peak = np.max(np.abs(y))
    if peak > 0.999: y *= 0.999/peak
    sf.write(path, y, sr, subtype=info.subtype)
    return None, f"flattened (drift {np.min(drift):+.0f}..{np.max(drift):+.0f} c)"
def static(path, key):   # sustained / looped notes: one fixed correction from the whole note (vibrato allowed)
    x, sr = sf.read(path, always_2d=True); x = x.mean(axis=1); want = 440*2**((key-69)/12)
    win = max(4096, int(4*sr/want)); r = []
    for t0 in np.arange(0.15, len(x)/sr - win/sr, 0.04):
        seg = x[int(t0*sr):int(t0*sr)+win]
        if np.mean(seg**2) < 1e-7: continue
        f = yin_frame(seg, sr, want/1.4, want*1.4)
        if f: r.append(1200*np.log2(f/want))
    if len(r) < 8: return None
    r = np.array(r); med = np.median(r)
    if np.median(np.abs(r-med)) > 12 or abs(med) > 60: return None
    return float(med)
def job(a):
    path, key, looped = a
    try:
        if not looped and os.environ.get("LOOPED_ONLY"): return None, "skipped (done)"
        if looped: return None, "looped (kept)"
        return flatten(path, key)
    except Exception as e: return None, f"error {e}"
def main(sfz):
    txt = open(sfz).read(); base = re.search(r"default_path=(.*)", txt).group(1).strip()
    glob_loop = bool(re.search(r"<(global|group|control)>[^<]*loop_mode=loop", txt))
    regs = list(re.finditer(r"<region>[^\n]*", txt)); args = []
    for m in regs:
        r = m.group(0); s = re.search(r"sample=(\S+)", r).group(1)
        k = int(re.search(r"pitch_keycenter=(\d+)", r).group(1))
        args.append((os.path.join(os.path.dirname(sfz), base, s), k, "loop_start" in r or glob_loop))
    with Pool(2) as p: res = p.map(job, args)
    out, pos, stats = [], 0, {}
    for m, (tune, what) in zip(regs, res):
        out.append(txt[pos:m.start()]); r = m.group(0); pos = m.end()
        kind = what.split(" (")[0]; stats[kind] = stats.get(kind, 0) + 1
        if tune is not None:
            r = re.sub(r" tune=-?[\d.]+", "", r); v = round(tune, 1)
            if abs(v) >= 0.5: r = r.replace(" lokey=", f" tune={v:g} lokey=", 1)
        out.append(r)
    out.append(txt[pos:]); open(sfz, "w").write("".join(out))
    print(f"{sfz}: {len(regs)} notes -> " + ", ".join(f"{v} {k}" for k, v in sorted(stats.items())), flush=True)
for f in sys.argv[1:]: main(f)

# Set a region's SFZ tune from its settled pitch, only where two independent measurements (YIN, spectrum) agree.
import sys, re, os, numpy as np, soundfile as sf
from multiprocessing import Pool
exec(open('' + __import__('os').path.join(__import__('os').path.dirname(__file__), 'pitch_yin.py') + '').read().split("def measure")[0].split("from multiprocessing")[1].split("\n",1)[1])
def settled(path, key):
    x, sr = sf.read(path, always_2d=True); x = x.mean(axis=1); want = 440*2**((key-69)/12)
    t0, t1 = (0.8, 2.0) if len(x)/sr > 2.3 else (0.25, max(0.6, len(x)/sr - 0.1))
    win = max(8192, int(8*sr/want)); r = []
    for t in np.arange(t0, t1 - win/sr, 0.03):
        seg = x[int(t*sr):int(t*sr)+win]
        if np.mean(seg**2) < 1e-7: continue
        f = yin_frame(seg, sr, want/1.4, want*1.4)
        if f: r.append(1200*np.log2(f/want))
    if len(r) < 6: return None
    r = np.array(r); y = np.median(r)
    if np.median(np.abs(r-y)) > 8: return None
    seg = x[int(t0*sr):int(t1*sr)]
    if len(seg) < int(0.3*sr): return None
    X = np.abs(np.fft.rfft(seg*np.hanning(len(seg)), 1 << 20)); fr = np.fft.rfftfreq(1 << 20, 1/sr)
    est = []
    for h in (1, 2, 3):
        b = (fr > want*h*0.96) & (fr < want*h*1.04)
        if b.any(): est.append(1200*np.log2(fr[b][np.argmax(X[b])]/(want*h)))
    s = np.median(est)
    return float((y+s)/2) if abs(y-s) <= 4 else None
def job(a):
    try: return settled(*a)
    except Exception: return None
def main(sfz):
    txt = open(sfz).read(); base = re.search(r"default_path=(.*)", txt).group(1).strip()
    regs = list(re.finditer(r"<region>[^\n]*", txt)); args = []
    for m in regs:
        r = m.group(0); args.append((os.path.join(os.path.dirname(sfz), base, re.search(r"sample=(\S+)", r).group(1)),
                                     int(re.search(r"pitch_keycenter=(\d+)", r).group(1))))
    with Pool(2) as p: meas = p.map(job, args)
    out, pos, n_fix, n_ok, n_skip = [], 0, 0, 0, 0
    for m, c in zip(regs, meas):
        out.append(txt[pos:m.start()]); r = m.group(0); pos = m.end()
        old = re.search(r" tune=(-?[\d.]+)", r); oldv = float(old.group(1)) if old else 0.0
        if c is None or abs(c) > 60: n_skip += 1; out.append(r); continue
        err = c + oldv                              # what you hear now: recording + correction
        if abs(err) <= 5: n_ok += 1; out.append(r); continue
        v = round(-c, 1); r = re.sub(r" tune=-?[\d.]+", "", r)
        if abs(v) >= 0.5: r = r.replace(" lokey=", f" tune={v:g} lokey=", 1)
        n_fix += 1; out.append(r)
    out.append(txt[pos:]); open(sfz, "w").write("".join(out))
    print(f"{sfz}: {len(regs)} notes -> {n_ok} already in tune, {n_fix} corrected, {n_skip} not sure (left)", flush=True)
for f in sys.argv[1:]: main(f)

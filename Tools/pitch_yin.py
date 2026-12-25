# Re-measure every melodic region's real pitch (YIN, FFT difference function) and write SFZ tune = -measured.
import sys, re, os, numpy as np, soundfile as sf
from multiprocessing import Pool
def yin_frame(seg, sr, fmin, fmax):
    W = len(seg)//2; tmax = min(int(sr/fmin)+2, W-1); tmin = max(2, int(sr/fmax))
    x = seg.astype(np.float64); N = 1 << int(np.ceil(np.log2(2*len(x))))
    # r(t) = sum over n < W of x[n] x[n+t]  (window-limited, as YIN defines it)
    A = np.fft.rfft(x[:W], N); B = np.fft.rfft(x, N); acf = np.fft.irfft(np.conj(A)*B, N)[:tmax+2]
    c = np.concatenate([[0], np.cumsum(x**2)])
    e0 = c[W] - c[0]; et = c[np.arange(tmax+2)+W] - c[np.arange(tmax+2)]
    d = e0 + et - 2*acf; d[0] = 0
    cm = np.ones_like(d); cs = np.cumsum(d[1:]); cm[1:] = d[1:]*np.arange(1,len(d))/np.maximum(cs,1e-20)
    idx = np.where(cm[tmin:tmax] < 0.12)[0]
    if len(idx) == 0: return None
    t = idx[0] + tmin
    while t+1 < tmax and cm[t+1] < cm[t]: t += 1
    a,b,cc = cm[t-1],cm[t],cm[t+1]; den = a-2*b+cc
    return sr/(t + (0.5*(a-cc)/den if abs(den) > 1e-12 else 0))
def measure(path, key):
    x, sr = sf.read(path, always_2d=True); x = x.mean(axis=1)
    want = 440*2**((key-69)/12); win = max(4096, int(4*sr/want))
    res = []
    for t0 in np.arange(0.10, min(1.2, len(x)/sr - win/sr), 0.05):
        seg = x[int(t0*sr):int(t0*sr)+win]
        if np.mean(seg**2) < 1e-7: continue
        f = yin_frame(seg, sr, want/1.4, want*1.4)
        if f: res.append(1200*np.log2(f/want))
    if len(res) < 4: return None
    res = np.array(res); med = np.median(res)
    if np.median(np.abs(res-med)) > 6 or abs(med) > 60: return None   # unsure: leave as is
    return float(med)
def job(a):
    path, key = a
    try: return measure(path, key)
    except Exception: return None
def main(sfz):
    txt = open(sfz).read(); base = re.search(r"default_path=(.*)", txt).group(1).strip()
    regs = list(re.finditer(r"<region>[^\n]*", txt)); args = []
    for m in regs:
        r = m.group(0); s = re.search(r"sample=(\S+)", r).group(1)
        k = int(re.search(r"pitch_keycenter=(\d+)", r).group(1))
        args.append((os.path.join(os.path.dirname(sfz), base, s), k))
    with Pool(2) as p: meas = p.map(job, args)
    out, pos, changed, unsure, big = [], 0, 0, 0, 0
    for m, c in zip(regs, meas):
        out.append(txt[pos:m.start()]); r = m.group(0); pos = m.end()
        old = re.search(r" tune=(-?[\d.]+)", r); oldv = float(old.group(1)) if old else 0.0
        if c is None: unsure += 1; out.append(r); continue
        newv = round(-c, 1); r = re.sub(r" tune=-?[\d.]+", "", r)
        if abs(newv) >= 0.5: r = r.replace(" lokey=", f" tune={newv:g} lokey=", 1) if " lokey=" in r else r + f" tune={newv:g}"
        if abs(newv - oldv) >= 1: changed += 1
        if abs(newv - oldv) >= 10: big += 1
        out.append(r)
    out.append(txt[pos:]); open(sfz, "w").write("".join(out))
    print(f"{sfz}: {len(regs)} notes, {changed} corrected ({big} by 10+ cents), {unsure} left as they were")
for f in sys.argv[1:]: main(f)

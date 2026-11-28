#!/usr/bin/env python3
"""V3.5: CD music tracks recorded from the arcade sound board (no Saturn audio).
  qsref2 (Z80 sound program + superctr's DL-1425 QSound DSP emulation) renders every music command 0x60-0x87,
  the loop is found in the audio (hint: the key-on period of arcmus.json), the track is resampled to 44.1 kHz with the
  loop made a whole number of CD sectors (588 samples; tempo/pitch change < 0.03 %), and mus_tab.h is written:
  mode 2 (play to `end`, jump back to `start`, sectors after INDEX 01) or 0 (once).
usage: arcwav.py render|build [codes...]   (render: qsref2 -> RENDER/rXX.wav; build: WAVOUT/WOFA Track NN.wav + MUSTAB)
env: QSREF2 (renderer), Z80DIR (z80_op.bin / z80_da.bin, kabuki.py), ROMDIR (tk2_qa.5k, tk2-q1..q4), RENDER, WAVOUT, MUSTAB"""
import sys, os, json, subprocess, struct, numpy as np
from fractions import Fraction
from scipy.signal import resample_poly
D = os.path.dirname(os.path.abspath(__file__))
FSF = Fraction(60000000, 2 * 1248); FS = float(FSF)   # QSound sample rate 24038.46 Hz
SR, SEC = 44100, 588
RD = os.environ.get('RENDER', '/tmp/am'); OUTD = os.environ.get('WAVOUT', D + '/wav')
ARC = json.load(open(D + '/arcmus.json')); MAP = json.load(open(D + '/mus_map.json'))
ARC['7e'] = {'P': 67.41, 'L': 0.0}          # no key-on period in arcmus.json (the log was too short): from a 200 s qsref2 log
ONCE = {0x71, 0x72, 0x7B, 0x81, 0x76, 0x79}    # jingles / endings (same choice as the Saturn table)
T0 = 0.5                                       # the command goes in at 0.5 s

def secs(c):
    a = ARC['%02x' % c]
    if c in ONCE: return min(a.get('last', a.get('L', 0)) + 12, 300)
    if 'P' in a and a['P'] > 1: return min(a['L'] + 4 * a['P'] + 25, 640)
    return 400

def render(codes):
    os.makedirs(RD, exist_ok=True); jobs = []
    for c in codes:
        cmd = [os.path.abspath(os.environ.get('QSREF2', D + '/qsref2')), '%s/r%02x.wav' % (RD, c), '%.1f' % secs(c), '00 %02x ff 00 00 ff 00 10 00 00 00 00 00 ff ff@%.1f' % (c, T0)]
        jobs.append(subprocess.Popen(cmd, cwd=os.environ.get('Z80DIR', D), env=dict(os.environ, ROMDIR=os.path.abspath(os.environ.get('ROMDIR', D + '/../work/rom'))), stdout=subprocess.DEVNULL))
        while sum(j.poll() is None for j in jobs) >= os.cpu_count(): jobs[0].wait() if jobs[0].poll() is None else jobs.pop(0)
    for j in jobs: j.wait()

def load(c):
    return np.fromfile('%s/r%02x.wav' % (RD, c), '<i2', offset=44).reshape(-1, 2).astype(np.float64)

def err(m, a, lag, W):
    x = m[a:a + W]; y = m[a + lag:a + lag + W]
    return np.sqrt(((x - y) ** 2).mean() / max((x ** 2).mean(), 1e-9))

def envelope(m, rate):
    h = FS / rate; n = int(len(m) / h)
    idx = (np.arange(n + 1) * h).astype(int); c = np.concatenate([[0], np.cumsum(np.abs(m))])
    return (c[idx[1:]] - c[idx[:-1]]) / np.diff(idx)

def eerr(e, s, lag, W):
    x = e[s:s + W]; y = e[s + lag:s + lag + W]
    return np.sqrt(((x - y) ** 2).mean() / max((x ** 2).mean(), 1e-9))

def find_loop(x, c):
    """(start sample, period in samples (float), envelope error) of the repeating part, or None.
    The arcade's tempo counter is not a whole number of 250 Hz ticks a bar, so a repeat is only the same to ~4 ms:
    the period comes from the 1 kHz amplitude envelope, the loop splice gets a crossfade (build)."""
    a = ARC['%02x' % c]; m = x.mean(1); R = 1000.0; e = np.convolve(envelope(m, R), np.ones(20) / 20, 'same')   # 20 ms smoothing
    if 'P' in a and a['P'] > 1: hints, L = [k * a['P'] for k in (1, 2, 3, 4, 5)], a['L']
    else:
        h = envelope(m, 200.0); h = h - h.mean(); f = np.fft.rfft(h, 2 * len(h)); ac = np.fft.irfft(f * np.conj(f))[:len(h) // 2]
        ac /= np.arange(len(h), len(h) - len(ac), -1); pk = []
        for i in np.argsort(-ac[5 * 200:]):
            p = (5 * 200 + i) / 200.0
            if all(abs(p - q) > 0.5 for q in pk): pk.append(p)
            if len(pk) == 4: break
        hints, L = sorted({round(k * p, 3) for p in pk for k in (1, 2, 3, 4) if k * p < len(m) / FS / 2.2}), 0.0
    s = int((T0 + L + 1.0) * R); res = []
    for P in hints:
        W = int(min(P, 10.0) * R); lo, hi = int(P * R * 0.99), int(P * R * 1.01) + 1
        if s + hi + W > len(e): continue
        errs = [(eerr(e, s, g, W), g) for g in range(lo, hi)]
        er, g = min(errs)
        e0, e1, e2 = (eerr(e, s, g + d, W) for d in (-1, 0, 1)); den = e0 - 2 * e1 + e2
        res.append((er, g + (0.5 * (e0 - e2) / den if den > 0 else 0.0)))
    if not res: return None
    emin = min(r[0] for r in res)
    if 'P' in a and a['P'] > 1: er, lag = next(r for r in res if r[0] <= max(emin * 1.3, 0.12))   # the shortest multiple of the key-on period that repeats as well
    else: er, lag = next(r for r in res if r[0] <= emin * 1.1)
    if er > 0.25: return None
    st = s; step = int(0.25 * R); W = int(min(lag / R, 10.0) * R)
    while st - step > int(T0 * R) and eerr(e, st - step, int(round(lag)), W) < max(er * 1.5, 0.1): st -= step
    return int(st / R * FS), lag / R * FS, er

def build(codes):
    os.makedirs(OUTD, exist_ok=True)
    res = {}; peak = 0; tr = {}
    for c in codes:
        x = load(c)[int(T0 * FS):]
        lp = None if c in ONCE else find_loop(load(c), c)
        if lp:
            st, P, e = lp; st -= int(T0 * FS)
            k = max(1, round(P / FS * SR / SEC))                  # loop length in sectors
            ratio = Fraction(k * SEC / (P / FS * SR)).limit_denominator(4000)   # tempo factor (~1)
            S_out = st / FS * SR * float(ratio)
            S = int(np.ceil(S_out / SEC)) * SEC                     # loop start on a sector
            E = S + k * SEC
            need = (E / SR + 3.0) / float(ratio) * FS                # source samples up to 3 s past the loop end
            assert need <= len(x), (hex(c), need, len(x))
            fr = (Fraction(SR) * ratio / FSF).limit_denominator(20000)
            y = resample_poly(x[:int(need) + 64], fr.numerator, fr.denominator, axis=0)
            y = y[:E + 3 * SR].copy()
            f = int(0.06 * SR); w = np.sin(np.linspace(0, np.pi / 2, f))[:, None] ** 2   # 60 ms: E-f..E -> S-f..S
            pre = np.concatenate([np.zeros((max(0, f - S), 2)), y[max(0, S - f):S]])
            y[E - f:E] = y[E - f:E] * (1 - w) + pre * w
            res[c] = dict(mode=2, start=S // SEC, end=E // SEC, P=P / FS, err=round(e, 4), tempo=float(ratio))
        else:
            fr = Fraction(SR) / FSF
            y = resample_poly(x, fr.numerator, fr.denominator, axis=0)
            nz = np.where(np.abs(y).max(1) > 8)[0]; y = y[:(nz[-1] + SR // 2) if len(nz) else SR]
            res[c] = dict(mode=0, start=0, end=0)
        tr[c] = y; peak = max(peak, np.abs(y).max())
    gain = float(os.environ.get('GAIN', 0)) or 29000.0 / peak       # one gain for every track: the arcade's levels kept
    for c, y in tr.items():
        t = MAP['%02X' % c]; z = np.clip(np.round(y * gain), -32768, 32767).astype('<i2')
        z = np.concatenate([z, np.zeros(((-len(z)) % SEC, 2), '<i2')])   # whole sectors
        b = z.tobytes()
        with open('%s/%s %02d.wav' % (OUTD, os.environ.get('TRACKNAME', 'WOFA Track'), t), 'wb') as f:
            f.write(struct.pack('<4sI4s4sIHHIIHH4sI', b'RIFF', 36 + len(b), b'WAVE', b'fmt ', 16, 1, 2, SR, SR * 4, 4, 16, b'data', len(b))); f.write(b)
        res[c].update(track=t, secs=round(len(z) / SR, 1))
    json.dump({'%02x' % c: v for c, v in res.items()} | {'gain': gain}, open(RD + '/arcwav.json', 'w'), indent=1)
    rows = []
    for c in range(0x60, 0x88):
        r = res.get(c) or {'track': MAP['%02X' % c], 'mode': 0, 'start': 0, 'end': 0}
        why = 'once' if r['mode'] == 0 else 'loop %.2fs (err %.3f, tempo x%.5f)' % (r['P'], r['err'], r['tempo'])
        rows.append('    { %2d, %d, %5d, %5d },   /* %02X T%02d %s */' % (r['track'], r['mode'], r['start'], r['end'], c, r['track'], why))
    L = ['/* generated by snd/arcwav.py: arcade music command 0x60 + i -> CD track recorded from the arcade sound board, mode (0 once,',
         '   1 the whole track loops, 2 loops: at end the play jumps back to start; both in sectors after the track start) */',
         'struct mus { unsigned char track, mode; unsigned short start, end; };', 'static const struct mus mus_tab[40] = {'] + rows + ['};']
    open(os.environ.get('MUSTAB', D + '/../p1/data/mus_tab.h'), 'w').write('\n'.join(L) + '\n')
    print('\n'.join(L)); print('gain %.3f' % gain)

if __name__ == '__main__':
    codes = [int(a, 16) for a in sys.argv[2:]] or list(range(0x60, 0x88))
    (render if sys.argv[1] == 'render' else build)(codes)

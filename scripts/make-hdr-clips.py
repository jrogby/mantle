#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["numpy"]
# ///
"""
Synthetic HDR test clips for the ToneMap module (none of the shipped media is
HDR). Writes 10-bit HEVC (hvc1, AVFoundation-readable) with BT.2020 colour and
HDR10 metadata into media/ (git-ignored):

  hdr-pq-chart.mp4   PQ test chart: grey steps of known luminance (0.1 ..
                     4000 nits), BT.2020 / BT.709 colour patches at 100 and
                     1000 nits, and a moving 4000-nit highlight
  hdr-pq-<src>.mp4   an SDR clip expanded to HDR10 (PQ, highlights up to
                     --peak nits, SDR white at 203 nits as in BT.2408)
  hdr-hlg-<src>.mp4  the same as HLG (1000-nit nominal display)

Usage: uv run scripts/make-hdr-clips.py [--src media/target-1080p.mp4]
       [--seconds 5] [--peak 1000]
Real HDR footage (iPhone HLG / Dolby Vision, HDR10 VR) works the same way:
put it in media/.
"""

import argparse
import json
import os
import subprocess
import sys

import numpy as np

# ---------------------------------------------------------------- transfer functions

M1, M2 = 2610 / 16384, 2523 / 4096 * 128
C1, C2, C3 = 3424 / 4096, 2413 / 4096 * 32, 2392 / 4096 * 32


def pq_oetf(nits):  # absolute luminance -> PQ signal 0..1
    y = np.clip(nits / 10000.0, 0, 1) ** M1
    return ((C1 + C2 * y) / (1 + C3 * y)) ** M2


HLG_A, HLG_B, HLG_C = 0.17883277, 0.28466892, 0.55991073


def hlg_from_display(rgb_nits, peak=1000.0):
    """display light (nits, BT.2020) -> HLG signal: inverse OOTF, then OETF"""
    gamma = 1.2 + 0.42 * np.log10(peak / 1000.0)
    yd = np.maximum(0.2627 * rgb_nits[..., 0] + 0.6780 * rgb_nits[..., 1] + 0.0593 * rgb_nits[..., 2], 1e-6) / peak
    scene = rgb_nits / peak * (yd ** ((1 - gamma) / gamma))[..., None]
    scene = np.clip(scene, 0, 1)
    return np.where(scene <= 1 / 12, np.sqrt(3 * scene), HLG_A * np.log(np.maximum(12 * scene - HLG_B, 1e-9)) + HLG_C)


# BT.709 -> BT.2020 primaries (linear light)
M709_2020 = np.array([[0.627404, 0.329283, 0.043313], [0.069097, 0.919540, 0.011362], [0.016391, 0.088013, 0.895595]])

# ---------------------------------------------------------------- YCbCr 4:2:0 10-bit


def to_yuv420p10(rgb):
    """non-linear R'G'B' 0..1 (BT.2020) -> yuv420p10le bytes (video range, BT.2020 NCL)"""
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    y = 0.2627 * r + 0.6780 * g + 0.0593 * b
    cb = (b - y) / 1.8814
    cr = (r - y) / 1.4746
    h, w = y.shape

    def sub(c):
        return 0.25 * (c[0::2, 0::2] + c[1::2, 0::2] + c[0::2, 1::2] + c[1::2, 1::2])

    Y = np.clip(np.round(64 + 876 * y), 64, 940).astype("<u2")
    U = np.clip(np.round(512 + 896 * sub(cb)), 64, 960).astype("<u2")
    V = np.clip(np.round(512 + 896 * sub(cr)), 64, 960).astype("<u2")
    return Y.tobytes() + U.tobytes() + V.tobytes()


def encoder(path, w, h, fps, transfer, max_cll, max_fall):
    trc = {"pq": "smpte2084", "hlg": "arib-std-b67"}[transfer]
    # mastering display: P3-D65 primaries, 1000 (or max_cll) nits, as most HDR10 masters
    md = "G(13250,34500)B(7500,3000)R(34000,16000)WP(15635,16450)L(%d,1)" % (max(1000, max_cll) * 10000)
    x265 = ["colorprim=bt2020", "transfer=" + trc, "colormatrix=bt2020nc", "range=limited", "log-level=error", "crf=18"]
    if transfer == "pq":
        x265 += ["hdr10=1", "master-display=" + md, "max-cll=%d,%d" % (max_cll, max_fall)]
    cmd = ["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "yuv420p10le", "-s", "%dx%d" % (w, h), "-r", str(fps),
           "-i", "-", "-c:v", "libx265", "-preset", "medium", "-pix_fmt", "yuv420p10le", "-x265-params", ":".join(x265),
           "-color_primaries", "bt2020", "-color_trc", trc, "-colorspace", "bt2020nc", "-color_range", "tv",
           "-tag:v", "hvc1", "-movflags", "+faststart", path]
    return subprocess.Popen(cmd, stdin=subprocess.PIPE)


# ---------------------------------------------------------------- clips


def chart(path, seconds, fps=25, w=1920, h=1080):
    steps = [0.1, 1, 5, 20, 50, 100, 203, 400, 600, 1000, 2000, 4000]
    base = np.zeros((h, w, 3))
    sw = w // len(steps)
    for i, n in enumerate(steps):  # grey steps, top half
        base[60:h // 2 - 20, i * sw + 6:(i + 1) * sw - 6] = n
    # colour patches, bottom: BT.709 primaries/secondaries (inside both gamuts)
    # at 100 and 1000 nits, then BT.2020 primaries (outside BT.709) at 100 nits
    cols709 = [(1, 0, 0), (0, 1, 0), (0, 0, 1), (0, 1, 1), (1, 0, 1), (1, 1, 0)]
    pw = w // 15
    x = 20
    for nits in (100, 1000):
        for c in cols709:
            lin = M709_2020 @ np.array(c, float)
            lin = lin / (0.2627 * lin[0] + 0.6780 * lin[1] + 0.0593 * lin[2]) * nits * 0.3
            base[h // 2 + 40:h - 220, x:x + pw - 8] = lin
            x += pw
    x = 20
    for c in [(1, 0, 0), (0, 1, 0), (0, 0, 1)]:  # BT.2020 primaries
        lin = np.array(c, float) * 100 / (0.2627 * c[0] + 0.6780 * c[1] + 0.0593 * c[2]) * 0.3
        base[h - 190:h - 40, x:x + pw - 8] = lin
        x += pw
    # smooth luminance ramp 0..4000 nits (log), bottom right
    ramp = 0.1 * (40000 ** np.linspace(0, 1, w - x - 40))
    base[h - 190:h - 40, x + 20:w - 20] = ramp[None, :, None]
    yy, xx = np.mgrid[0:h, 0:w]
    enc = encoder(path, w, h, fps, "pq", 4000, 400)
    for f in range(int(seconds * fps)):
        img = base.copy()
        cx = 200 + (w - 400) * f / max(1, seconds * fps - 1)
        d = np.hypot(xx - cx, yy - (h // 2 + 10)) / 18.0
        img += (4000 * np.exp(-d * d))[..., None]  # moving specular highlight
        enc.stdin.write(to_yuv420p10(pq_oetf(img)))
    enc.stdin.close()
    enc.wait()


def probe(src):
    out = subprocess.check_output(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
                                   "stream=width,height,r_frame_rate", "-of", "json", src])
    s = json.loads(out)["streams"][0]
    num, den = s["r_frame_rate"].split("/")
    return s["width"] // 2 * 2, s["height"] // 2 * 2, round(float(num) / float(den), 3)


def expand(src, out_pq, out_hlg, seconds, peak):
    """SDR (BT.709, gamma 2.4) -> HDR: SDR white at 203 nits, the top of the
    range expanded smoothly up to 'peak' nits (a simple inverse tone map)"""
    w, h, fps = probe(src)
    n = int(seconds * fps)
    dec = subprocess.Popen(["ffmpeg", "-v", "error", "-i", src, "-frames:v", str(n), "-vf", "crop=%d:%d:0:0" % (w, h),
                            "-f", "rawvideo", "-pix_fmt", "rgb48le", "-"], stdout=subprocess.PIPE)
    pq = encoder(out_pq, w, h, fps, "pq", int(peak), 250)
    hlg = encoder(out_hlg, w, h, fps, "hlg", int(peak), 250)
    fsize = w * h * 3 * 2
    while True:
        buf = dec.stdout.read(fsize)
        if len(buf) < fsize:
            break
        sdr = np.frombuffer(buf, "<u2").reshape(h, w, 3) / 65535.0
        lin = sdr ** 2.4  # BT.1886 display light, 0..1
        lin = lin @ M709_2020.T
        y = 0.2627 * lin[..., 0] + 0.6780 * lin[..., 1] + 0.0593 * lin[..., 2]
        # luminance gain: 1 below 0.6, rising to peak/203 at SDR white
        t = np.clip((y - 0.6) / 0.4, 0, 1)
        gain = 1 + (peak / 203.0 - 1) * t ** 3
        nits = lin * (203.0 * gain)[..., None]
        pq.stdin.write(to_yuv420p10(pq_oetf(nits)))
        hlg.stdin.write(to_yuv420p10(hlg_from_display(nits, 1000.0)))
    for e in (pq, hlg):
        e.stdin.close()
        e.wait()
    dec.wait()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--src", default="media/target-1080p.mp4", help="SDR clip to expand to HDR")
    ap.add_argument("--seconds", type=float, default=5)
    ap.add_argument("--peak", type=float, default=1000, help="peak luminance of the expanded clip (nits)")
    ap.add_argument("--out", default="media")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    p = os.path.join(a.out, "hdr-pq-chart.mp4")
    print("writing", p)
    chart(p, a.seconds)
    if a.src:
        name = os.path.splitext(os.path.basename(a.src))[0].replace("target-", "")
        p1, p2 = os.path.join(a.out, "hdr-pq-%s.mp4" % name), os.path.join(a.out, "hdr-hlg-%s.mp4" % name)
        print("writing", p1, p2)
        expand(a.src, p1, p2, a.seconds, a.peak)
    return 0


if __name__ == "__main__":
    sys.exit(main())

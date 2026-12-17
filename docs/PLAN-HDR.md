# HDR module (2026-12-17)
Status: Done (commits 5c126c6, cff86e8, 2b0e543). Open items under "Open".

Goal: HDR → SDR with good quality and speed; experimental tone mapping controls (f-stops,
exposure compensation) and shader presets.

Result:
- No learned HDR→SDR model is usable for video (photo/linear-radiance TMOs, no ONNX, flicker;
  recent video work is SDR→HDR). Research: ml-models-ops `catalog/hdr-tone-mapping/README.md`.
- "Models": Apple's conversion (Video `hdr sdr`, default) and GPU shader operators in `ToneMap`
  (Video `hdr keep` → 10-bit x420 frames).
- `ToneMap`: exposure (f-stops), metering (average / center / center_sbs) + compensation,
  BT.2390 / Hable / ACES / AgX / Reinhard / Mobius, MaxCLL or dynamic scene peak, gamut
  compression; presets natural, filmic, aces, agx, punchy, bright, soft. ~1.4 ms 1080p, ~4 ms 8K.
- Test clips: `scripts/make-hdr-clips.py` (synthetic PQ chart, PQ + HLG clip). Apple's conversion
  clips everything above ~400 nits on the chart; BT.2390 keeps steps up to ~2000 nits.

Open:
- Real iPhone HLG / Dolby Vision clips (profile 5 untested), HDR VR footage.
- 10-bit HDR output in VideoWriter, if wanted.

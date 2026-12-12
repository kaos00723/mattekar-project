# Recorded surf

The Ambience bus plays a stereo loop at the coast. The mono break and lap takes
follow nearby wave sets. The wash tails play at the waterline as the foam arrives.

The bank uses the CC0 Freesound HQ MP3 previews listed in CREDITS.md.
The art-lab recipe verifies the source files against the SHA-256 values in
`manifests/audio/surf-sources.json` and checks the Freesound catalogue for CC0
before decoding. From mattekar-art-lab, run the following with FFmpeg and NumPy
available to reproduce the PCM16 cuts, credits, manifest and provenance.

```
python scripts/audio/prepare_surf_audio.py --promote <Mattekar checkout>
```

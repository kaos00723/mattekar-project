# Autumn sounds

In Autumn the World bus adds a soft leaf scuff to a stride
that lands in visible ground litter. An isolated leaf is quieter than a bed.
Use `ac.audio.LeafScuffVolume 0` for a comparison without the layer.

The [CC0 field recording](CREDITS.md) supplies ten steps on wet leaves.
The mix keeps the low-mid press and rolls off the sharpest rustle. A
33 ms fade-in softens the onset. Each take lasts 252 ms with a 0.10 peak
ceiling before the in-game trim of -18 dB.

Nearby broadleaf crowns play a short spatial rustle on the Ambience bus
as a gust passes. The wind field at the tree controls the level. Three
gentle passages swell slowly and roll off the low roar. Only strong fronts
in high wind can pick the two fuller passages. A stand shares one voice
with at least eight seconds between starts. Open ground adds no wind bed.

The `geese` take plays once on Ambience over temperate open country or
near water. Passes are at least three minutes apart and most likely around
dawn and dusk. The calls follow the Autumn blend and fall silent indoors,
in storms and at night. [Recording credits](CREDITS.md) cover all three layers.

Regenerate the bank from the art lab with
`python scripts/audio/prepare_surf_audio.py --autumn --promote <mattekar-checkout>`.
The AcBridge build stages the manifest and its WAV files.

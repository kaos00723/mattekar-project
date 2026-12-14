# Autumn leaf scuffs

In the Autumn preview the World bus adds a soft leaf scuff to a stride
that lands in visible ground litter. An isolated leaf is quieter than a bed.
Use `ac.audio.LeafScuffVolume 0` for a comparison without the layer.

The [CC0 field recording](CREDITS.md) supplies ten steps on wet leaves.
The mix keeps the low-mid press and rolls off the sharpest rustle. A
33 ms fade-in softens the onset. Each take lasts 252 ms with a 0.10 peak
ceiling before the in-game trim of -18 dB.

Regenerate the bank from the art lab with
`python scripts/audio/prepare_surf_audio.py --autumn --promote <mattekar-checkout>`.
The AcBridge build stages the manifest and its WAV files.

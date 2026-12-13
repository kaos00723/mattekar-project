# Freshwater ambience

In Remastered, the Ambience bus places a small current along running water
and blends in a faster creek recording as the downstream flow field speeds up.
Waves lap at the edges of standing fresh water. Wind and the amount of
open water around the bank control their level. Ocean surf and player wading
have their own banks.

Use `ac.audio.FreshwaterVolume 0` to mute these loops and
`ac.audio.FreshwaterVolume 1` to restore the default.

The [three CC0 field recordings](CREDITS.md) come from Freesound HQ MP3
previews. The recipe trims, limits and crossfades the recordings for mono
spatial playback. To regenerate the bank from the art lab checkout, run

```
python scripts/audio/prepare_surf_audio.py --freshwater --promote <mattekar-checkout>
```

The AcBridge build stages the prepared bank into Content.

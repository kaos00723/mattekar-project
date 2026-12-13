# Winter

With Winter on (ADR 0062), two recorded layers play on Winter ground: terrain the season
covers, and the existing snow terrain. Default never plays either.

- **Snow crunch** (World bus): one short mono footfall per stride while the player moves
  over covered ground, off roads and outside rooms. The cadence and level rise with the
  pace, as the wading strokes do. Use `ac.audio.SnowCrunchVolume 0` to mute it.
- **Winter bed** (Ambience bus): a calm winter-forest loop that stands in for the region's
  terrain ambience while the player is on Winter ground, fading over three seconds as they
  step on or off it. Surf and weather keep playing. Use `ac.audio.WinterBedVolume 0` to give
  the ambience back to the region.

Retail's snow-region ambience was the reference for the mood only; nothing of it is used.
The [CC0 recordings](CREDITS.md) are cut from Freesound HQ MP3 previews. The crunches take
a 16 ms fade-in and a dedicated lookahead limiter during preparation. Its peak ceiling is
0.14 (-17.1 dBFS), below the wading steps' 0.24. To regenerate this bank
from the art lab checkout, run

```
python scripts/audio/prepare_surf_audio.py --winter --promote <mattekar-checkout>
```

The AcBridge build copies the prepared bank into Content for playback.

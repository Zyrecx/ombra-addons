# Ombra add-ons

The official add-ons for [Ombra](https://github.com/Zyrecx/ombra). Each one is a separate program
that Ombra starts to do one job; see Ombra's `sdk/README.md` for how add-ons work.

| Add-on | What it does |
|---|---|
| [Motion blur](motion-blur) | "Motion blur" on a clip: blends each frame with the frames around it, like a camera's shutter, and saves the clip at 60 fps. Needs a clip recorded at 120 fps or more. |
| [Game events](game-events) | Marks your kills, deaths and wins in what Ombra records, and can save a clip of the big ones. Runs while you play a game it covers: Counter-Strike 2 for now. |

## Building

Windows, Visual Studio 2022 or later (Build Tools are enough) with the Windows SDK, CMake and
Ninja.

```
powershell -ExecutionPolicy Bypass -File build.ps1
```

builds into `build\Release` and runs the tests. Each add-on's folder there (for example
`build\Release\motion-blur`) holds its `addon.json` and exe, ready to link with
`ombra addon dev <folder>` and run with `ombra addon run <id> <clip>`, or `--game <exe>` in the
clip's place for one that runs with a game (see "Trying your add-on" in the SDK guide).

`sdk/ombra.h` and `sdk/ombra_cs2.h` are copies of the files in Ombra's `sdk` (MIT, `sdk/LICENSE`),
taken at Ombra commit `f3dc984`. Update them by copying the files again.

## Licence

GPL-3.0 (`LICENSE`), except `sdk/`, which is MIT.

# Ombra add-ons

The official add-ons for [Ombra](https://github.com/Zyrecx/ombra). Get them in Ombra, under
Settings > Add-ons.

| Add-on | What it does |
|---|---|
| [Game events](game-events) | Marks your best moments and can clip them for you. Comes with Ombra. Supported games: Counter-Strike 2, with more to come. |
| [Motion blur](motion-blur) | Adds motion blur to clips recorded at 120 fps or more. |

Want to make your own? Start with the [add-on guide](https://github.com/Zyrecx/ombra/blob/main/sdk/README.md).

## Building

Windows, Visual Studio 2022 or later (Build Tools are enough) with the Windows SDK, CMake and
Ninja.

```
powershell -ExecutionPolicy Bypass -File build.ps1
```

builds into `build\Release` and runs the tests. Each add-on's folder there (for example
`build\Release\motion-blur`) holds its `addon.json` and exe, ready to link with
`ombra addon dev <folder>` and run with `ombra addon run <id> <clip>`, or `--game <exe>` in the
clip's place for one that runs with a game (see
[Trying your add-on](https://github.com/Zyrecx/ombra/blob/main/sdk/README.md#trying-your-add-on)).

`sdk/` is a copy of the headers in [Ombra's `sdk`](https://github.com/Zyrecx/ombra/tree/main/sdk), kept
here so this repo builds on its own. It was taken at Ombra commit `ff1f604`; update it by copying the
files again.

## Licence

GPL-3.0 (`LICENSE`), except `sdk/`, which is MIT.

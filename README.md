# Ombra add-ons

The official add-ons for [Ombra](https://github.com/Zyrecx/ombra). Each one is a separate program
that Ombra starts to do one job; see Ombra's `sdk/README.md` for how add-ons work.

| Add-on | What it does |
|---|---|
| [Motion blur](motion-blur) | "Motion blur" on a clip: blends each frame with the frames around it, like a camera's shutter, and saves the clip at 60 fps. Needs a clip recorded at 120 fps or more. |

## Building

Windows, Visual Studio 2022 or later (Build Tools are enough) with the Windows SDK, CMake and
Ninja.

```
powershell -ExecutionPolicy Bypass -File build.ps1
```

builds into `build\Release` and runs the tests. Each add-on's folder there (for example
`build\Release\motion-blur`) holds its `addon.json` and exe, ready to link with
`ombra addon dev <folder>` and run with `ombra addon run <id> <clip>` (see "Trying your add-on" in
the SDK guide).

`sdk/ombra.h` is a copy of Ombra's `sdk/ombra.h` (MIT, `sdk/LICENSE`), taken at Ombra commit
`14cac4c`. Update it by copying the file again.

## Licence

GPL-3.0-or-later (`LICENSE`), except `sdk/`, which is MIT.

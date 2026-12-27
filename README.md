<p align="center">
  <img src="docs/img/ombra-mark.svg" alt="" width="84">
</p>

<h1 align="center">Ombra add-ons</h1>

<p align="center">
  <b>The official add-ons for <a href="https://github.com/Zyrecx/ombra">Ombra</a>.</b><br>
  Get them in Ombra, under Settings &gt; Add-ons.
</p>

<p align="center">
  <a href="https://github.com/Zyrecx/ombra/releases/latest">Get Ombra</a> &nbsp;·&nbsp; <a href="https://github.com/Zyrecx/ombra/blob/main/sdk/README.md">Make your own</a>
</p>

<table align="center">
<tr>
<td width="112" align="center"><a href="game-events"><img src="docs/img/game-events.png" alt="" width="72"></a></td>
<td><b><a href="game-events">Game events</a></b> &nbsp;·&nbsp; comes with Ombra<br>
Marks your best moments and can clip them for you.<br>
Supported games: Counter-Strike 2, with more to come.</td>
</tr>
<tr>
<td width="112" align="center"><a href="motion-blur"><img src="docs/img/motion-blur.png" alt="" width="72"></a></td>
<td><b><a href="motion-blur">Motion blur</a></b><br>
Adds motion blur to a clip, from the clip's menu.<br>
Needs a clip recorded at 120 fps or more, saves a new one at 60 fps.</td>
</tr>
<tr>
<td width="112" align="center"><a href="performance"><img src="docs/img/performance.png" alt="" width="72"></a></td>
<td><b><a href="performance">Performance overlay</a></b><br>
Shows your fps over the game, and tells you when your clips lose frames.<br>
Write the line yourself: GPU load, temperature, power and memory clock can go in it.</td>
</tr>
<tr>
<td width="112" align="center"><a href="mini-player"><img src="docs/img/mini-player.png" alt="" width="72"></a></td>
<td><b><a href="mini-player">Mini player</a></b><br>
Shows the song or video that is playing, with its cover and buttons for previous, pause and next.<br>
Over your game, or always on the desktop.</td>
</tr>
</table>

<p align="center">All run sandboxed, with no internet access.</p>

## Make your own

An add-on is a small program in your own repo, and anyone can install it from its link. The
[add-on guide](https://github.com/Zyrecx/ombra/blob/main/sdk/README.md) starts with a first one to build.

<details>
<summary><b>Build these from source</b></summary>

Needs Visual Studio 2022 or later (or its Build Tools) with the Windows SDK, CMake and Ninja.

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1   # -> build\Release, and runs the tests
```

Then [link an add-on's folder](https://github.com/Zyrecx/ombra/blob/main/sdk/README.md#trying-your-add-on)
from `build\Release` to try it in Ombra.

`sdk/` is a copy of [Ombra's `sdk`](https://github.com/Zyrecx/ombra/tree/main/sdk) headers, taken at Ombra
commit `1019f67`.

</details>

## Licence

[GPL-3.0](LICENSE), except `sdk/`, which is [MIT](sdk/LICENSE).

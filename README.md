<p align="center"><img src="eye.png" width="160" alt="An amber eye"></p>

# Eyetek

An engine for Half-Life and its mods, with ray tracing, real physics, and a program for making mods.

### [Download Eyetek.zip](https://github.com/NoXDev-rblx/Eyetek/releases/latest/download/Eyetek.zip)

Screenshots, help and news: **[the Eyetek forum](https://noxdev-rblx.github.io/Eyetek/)**

1. Unpack it into a folder of its own.
2. Start `Eyetek.exe`. It finds Half-Life by itself if it's installed with Steam.
3. No Steam? Copy the `valve` folder of your Half-Life into the Eyetek folder and let it merge with the one that is already there.

You need your own copy of Half-Life and 64-bit Windows. The Vulkan renderer needs a graphics card with ray tracing. Without one, start `Play with OpenGL.bat` or `Play with software.bat`.

## Make a mod

Start `Eyetek Devkit.exe`. It makes a new mod and edits its HUD, menu, colors, fog, damage and health, and the running game follows what you save, except for damage and health, which change with the next map.

## Source code

| Folder | What it is |
| --- | --- |
| `engine` | The engine and its renderers, based on [Xash3D FWGS](https://github.com/FWGS/xash3d-fwgs) and [its Vulkan renderer by w23](https://github.com/w23/xash3d-fwgs) |
| `hlsdk-portable` | The game code, based on [hlsdk-portable](https://github.com/FWGS/hlsdk-portable), with [Jolt Physics](https://github.com/jrouwe/JoltPhysics) |
| `devkit` | The Eyetek Devkit, written in Rust with [iced](https://github.com/iced-rs/iced) |

`BUILDING.txt` says how to build it.

## Licences

The engine and the devkit are under the GPL, version 3 or later. The game code is made with Valve's Half-Life SDK, which has its own licence in `hlsdk-portable/LICENSE`. Eyetek is a fan project and isn't made or endorsed by Valve.

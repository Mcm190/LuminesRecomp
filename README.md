# Lumines Remastered Recompiled 

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

A native PC port of **Lumines Remastered** (PlayStation 4, CUSA11624, version 1.05) for Linux and Windows. The PS4 has the same kind of processor as a PC, so the game's own code runs directly on yours. A new runtime takes the place of the PS4's system software and turns its graphics work into Vulkan.

![Lumines Remastered at 4K](docs/images/gameplay-4k.jpg)

**No game code or data is in this repository**, and none will be in any release. You need your own copy of the game.

## The version you need

Only this one works. The program checks it and tells you if yours is a different one.

| | |
|---|---|
| **Game** | Lumines Remastered for PlayStation 4, USA |
| **Title ID** | `CUSA11624` |
| **Version** | **1.05** (`APP_VER 01.05`), so the base game with the 1.05 update merged into it |
| **Content ID** | `UP0751-CUSA11624_00-LUMINESREMASTERE` |
| **Format** | an extracted, decrypted dump: a folder with `eboot.bin`, `sce_sys`, `sce_module` and `Media` in it (about 1.1 GB) |
| **SHA-256 of `eboot.bin`** | `db9278c94175526871ace98082549b5af9e2c24a11c58a156ec621e399de13a2` |

The European and Japanese releases, version 1.00 without the update, `.pkg` files and the PC or Switch versions do not work. I can't help you find the game.

## Playing

1. Download the latest version from [Releases](../../releases/latest):
   - **Windows:** `LuminesRecomp-1.0.1-windows-x64.zip` (unzip it first, then start `LuminesRecomp.exe`)
   - **Linux and Steam Deck:** `LuminesRecomp-1.0.1-x86_64.AppImage` (make it executable first: `chmod +x`)
2. Start it and choose the folder of your dump, or drop the folder on the window.
3. Press **Play**. The first time it converts the game, which takes a few seconds.

That is all. There is nothing to install.

![The first window](docs/images/launcher.jpg)

You need a 64-bit processor with AVX and a graphics card with a Vulkan 1.3 driver, on Windows 10 or newer or on Linux with glibc 2.28 or newer.

On Linux use the AppImage, not the `.exe` in Proton. The Windows version flickers there.

### With RecompLauncher

[RecompLauncher](https://recomplauncher.com) can set it up from the same downloads. In its Easy Setup you pick your game folder once, it converts the game and starts it, and the common settings are on its own page.

## Screenshots

| | |
|:---:|:---:|
| ![Title screen](docs/images/title.jpg) | ![Main menu](docs/images/menu.jpg) |
| ![Shinin'](docs/images/skin-shinin.jpg) | ![Urbanization](docs/images/skin-urbanization.jpg) |
| ![Holiday in Summer](docs/images/skin-holiday-in-summer.jpg) | ![Aback](docs/images/skin-aback.jpg) |
| ![Da-Di-Do](docs/images/skin-da-di-do.jpg) | ![Take a dog out a walk](docs/images/skin-take-a-dog-out-a-walk.jpg) |
| ![Working in the Hole](docs/images/skin-working-in-the-hole.jpg) | ![Slipping](docs/images/skin-slipping.jpg) |
| ![Just...](docs/images/skin-just.jpg) | ![Morning Beats](docs/images/skin-morning-beats.jpg) |
| ![Roundabout](docs/images/skin-roundabout.jpg) | ![Sister Walk](docs/images/skin-sister-walk.jpg) |
| ![Shake Ya Body](docs/images/skin-shake-ya-body.jpg) | ![Square Dance](docs/images/skin-square-dance.jpg) |
| ![Talk 2 You](docs/images/skin-talk-2-you.jpg) | ![One skin turning into the next](docs/images/skin-change.jpg) |

The modes:

| | |
|:---:|:---:|
| ![Challenge](docs/images/challenge.jpg) | ![Skin Edit](docs/images/skin-edit.jpg) |
| ![Time Attack](docs/images/time-attack.jpg) | ![Puzzle](docs/images/puzzle.jpg) |
| ![Mission](docs/images/mission.jpg) | ![A new avatar badge](docs/images/avatar-badge.jpg) |
| ![VS CPU](docs/images/vs-cpu.jpg) | ![2P Battle](docs/images/2p-battle.jpg) |

![The end of a long Challenge round](docs/images/results.jpg)

## Features

- Resolutions from 720p to **4K**, or whatever your window needs. The game draws at that size, it is not scaled up.
- 60 pictures a second. The game's blocks fall by the frame, so that is its speed.
- Window or full screen, with VSync fast, on or off.
- Ultrawide screens show the game in 16:9 with a soft glow beside it, or black if you prefer.
- **Controllers** work as soon as you connect them: PlayStation, Xbox and everything else SDL knows, with vibration. Pulling one out pauses the game.
- **2P Battle** with two controllers, or a controller and the keyboard.
- Every key and button can be changed.
- Saves and trophies are kept, in plain files on your PC.

![Ultrawide with the glow beside the picture](docs/images/ultrawide-glow.jpg)

F1, Escape or both stick buttons (L3 + R3) open the PC options at any time:

| | |
|:---:|:---:|
| ![Graphics options](docs/images/options-graphics.jpg) | ![Controls options](docs/images/options-controls.jpg) |

## Controls

| Keyboard | PS4 button | What it does |
|---|---|---|
| Arrow keys, or A and D | D-pad | Move left and right |
| Down, or S | Down | Drop |
| Enter, X or Space | Cross | Turn right, OK |
| C or Backspace | Circle | Turn right, back |
| Z, V | Square, Triangle | Turn left |
| Q, E | L1, R1 | Turn left, turn right |
| P or Tab | Options | Pause |
| F1 or Escape | L3 + R3 | PC options |
| F11 or Alt + Enter | | Full screen |
| F12 | | Screenshot |

## Saves and settings

They are in `~/.local/share/LuminesRecomp` on Linux and `%LOCALAPPDATA%\LuminesRecomp` on Windows: `savedata/` has the saves, `lumines.ini` the settings and `logs/lumines.log` says what happened if something goes wrong. Please add that log if you open an issue, and never any game files.

## What is tested

I test on Linux with a Radeon RX 9070 XT. The Windows version I could only test in Proton on the same PC, with changes to my setup that stand in for a Windows graphics driver. I haven't had it on a real Windows PC yet, and neither version on NVIDIA or Intel cards. If you try one, tell me how it went in the [issues](../../issues). See the [changelog](CHANGELOG.md) for the rest.

## Building from source

On Linux, with CMake, Ninja, GCC or Clang, glslang, SDL3, Vulkan headers, FFmpeg and Boost from your distribution:

```sh
git clone --recursive https://github.com/Mcm190/LuminesRecomp
cd LuminesRecomp
./build.sh --test
out/LuminesRecomp
```

The downloads are made with one command each. They fetch and check all libraries themselves:

```sh
packaging/build.sh linux     # the AppImage, in a container (podman or docker)
packaging/build.sh windows   # the .zip, cross-built on Linux
```

GitHub builds both the same way, see [release.yml](.github/workflows/release.yml).

## Layout

| Path | What it is |
|---|---|
| `src/` | the runtime: memory, threads, files, sound, controllers, saves and trophies in place of the PS4's |
| `gpu/` | the graphics: PS4 GPU commands and shaders to Vulkan |
| `gpu/launcher/` | the first window and what converts the game on your PC |
| `gpu/options/` | the PC options |
| `packaging/` | what makes the downloads |
| `tests/` | tests, none of them needs the game |

## Credits and license

**This port stands on [bbport](https://github.com/deadinside28/bloodborne_pc) by [deadinside28](https://github.com/deadinside28) and its contributors**, the native PC port of Bloodborne. The runtime and the whole graphics layer come from there. I changed them for a Unity game and added the start window, the converter, the options, the second player and the packaging. Without that project this one would not exist, thank you.

bbport's graphics layer started from **[shadPS4](https://github.com/shadps4-emu/shadPS4)**, the PS4 emulator, so thank you to its team too.

Everyone and everything else is in [CREDITS.md](CREDITS.md).

GPL-2.0-or-later, see [LICENSE](LICENSE) and [NOTICE](NOTICE). Lumines Remastered was made by Resonair and published by Enhance. The game, its music and its name belong to their owners. This project is not connected to them or to Sony.

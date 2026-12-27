# Changelog

## 1.0.1

**Easy Setup in RecompLauncher now works from the downloads.**

![Lumines Remastered at 4K](https://raw.githubusercontent.com/Mcm190/LuminesRecomp/v1.0.1/docs/images/gameplay-4k.jpg)

- Both downloads now have `recomplauncher.json` in them. In 1.0.0 it was only in the repository, so RecompLauncher could not see it.
- The Windows version is now a `.zip`, because a single `.exe` can't carry that file. Unzip it and start `LuminesRecomp.exe`.
- After an update, RecompLauncher sees that the game is already converted.

The game itself has not changed, and your saves and settings stay where they are. If you already play 1.0.0 without RecompLauncher, you don't need this one.

## 1.0.0

**The first release: Lumines Remastered runs natively on Linux and Windows.**

![Lumines Remastered at 4K](https://raw.githubusercontent.com/Mcm190/LuminesRecomp/v1.0.0/docs/images/gameplay-4k.jpg)

- Pick the folder of your own dump, press Play. The game is converted on your PC in a few seconds.
- You need **Lumines Remastered for PS4, USA, `CUSA11624`, version 1.05**. No other release works.
- Challenge, Shuffle, Time Attack, Puzzle, Mission, VS CPU, 2P Battle and Skin Edit are there, with saves and trophies.
- Up to 4K, window or full screen, and a glow beside the picture on ultrawide screens.
- Controllers with vibration, two players, and every key and button can be changed.
- Easy Setup in RecompLauncher.

| Aback | Working in the Hole |
| --- | --- |
| ![Aback](https://raw.githubusercontent.com/Mcm190/LuminesRecomp/v1.0.0/docs/images/skin-aback.jpg) | ![Working in the Hole](https://raw.githubusercontent.com/Mcm190/LuminesRecomp/v1.0.0/docs/images/skin-working-in-the-hole.jpg) |
| ![Holiday in Summer](https://raw.githubusercontent.com/Mcm190/LuminesRecomp/v1.0.0/docs/images/skin-holiday-in-summer.jpg) | ![Da-Di-Do](https://raw.githubusercontent.com/Mcm190/LuminesRecomp/v1.0.0/docs/images/skin-da-di-do.jpg) |

### Testing and limits

- Tested on Linux with a Radeon RX 9070 XT: whole rounds of Challenge up to level 65 and Shuffle up to level 64, a VS CPU and a 2P Battle match, a Skin Edit round, and the start of the other modes.
- The Windows version is tested under Proton with changes to my setup that stand in for a Windows graphics driver. It has not been on a real Windows PC yet.
- In Proton as it is, the Windows version flickers and shows wrong textures. On Linux use the AppImage.
- Not tested yet: NVIDIA and Intel cards, the Steam Deck, Endless, and most of the Puzzle and Mission stages.

Built on [bbport](https://github.com/deadinside28/bloodborne_pc) and [shadPS4](https://github.com/shadps4-emu/shadPS4). Thank you! The rest is in the [credits](https://github.com/Mcm190/LuminesRecomp/blob/main/CREDITS.md).

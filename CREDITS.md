# Credits

## What this port is built on

- **[bbport](https://github.com/deadinside28/bloodborne_pc)**, the native PC port of Bloodborne, by [deadinside28](https://github.com/deadinside28) and its [contributors](https://github.com/deadinside28/bloodborne_pc/graphs/contributors). GPL-2.0-or-later. The runtime (`src/`) and the graphics layer (`gpu/`) are bbport's, changed here for a Unity game. Its files keep their copyright lines.
- **[shadPS4](https://github.com/shadps4-emu/shadPS4)** by the shadPS4 Emulator Project. GPL-2.0-or-later. bbport's graphics layer and shader translator started from its video core and shader recompiler and were rewritten part by part.

## Code in this repository

| | By | License |
|---|---|---|
| [FSR-Vulkan](https://github.com/FireBurn/FSR-Vulkan) | FireBurn | MIT |
| [FidelityFX](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) shaders and headers | AMD | MIT |
| [shadPS4-Bloodborne-DLSS-FSR](https://github.com/IFreemz/shadPS4-Bloodborne-DLSS-FSR), one header | IFreemz | MIT |
| [sirit](https://github.com/shadps4-emu/sirit) | the sirit and yuzu authors | BSD-3-Clause |
| [Dear ImGui](https://github.com/ocornut/imgui) | Omar Cornut and contributors | MIT |
| [LibAtrac9](https://github.com/Thealexbarney/LibAtrac9) | Alex Barney | MIT |
| [half](https://half.sourceforge.net) | Christian Rau | MIT |
| [SMAA](https://github.com/iryoku/smaa) | Jorge Jimenez and others | MIT |
| [DejaVu fonts](https://dejavu-fonts.github.io) | the DejaVu team, Bitstream | Bitstream Vera license |

## Libraries in the downloads

[SDL](https://libsdl.org), [FFmpeg](https://ffmpeg.org) (LGPL-2.1-or-later), [fmt](https://github.com/fmtlib/fmt), [xxHash](https://github.com/Cyan4973/xxHash), [Vulkan headers and loader](https://github.com/KhronosGroup), [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator), [robin-map](https://github.com/Tessil/robin-map), [magic_enum](https://github.com/Neargye/magic_enum), [xbyak](https://github.com/herumi/xbyak), [Boost](https://www.boost.org) and [miniz](https://github.com/richgel999/miniz).

Built with [llvm-mingw](https://github.com/mstorsjo/llvm-mingw), [glslang](https://github.com/KhronosGroup/glslang) and [SPIRV-Tools](https://github.com/KhronosGroup/SPIRV-Tools), and packed with [AppImage](https://github.com/AppImage/type2-runtime).

Their exact versions and sources are in [`packaging/deps.sh`](packaging/deps.sh). All license texts come with each release as `THIRD-PARTY-LICENSES.txt`.

## The game

Lumines Remastered was made by Resonair and published by Enhance. The game, its art, its music and its name belong to their owners. Nothing of it is in this repository or in the downloads.

If I forgot someone, please open an issue and I'll fix it.

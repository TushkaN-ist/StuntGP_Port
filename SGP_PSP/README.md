# Stunt GP for PSP

[Controls and game modes](PLAY.md) · [Multiplayer](NETWORK.md)

## Install on PSP

1. Download [the PSP ZIP](https://github.com/TushkaN-ist/StuntGP_Port/releases/download/v1.67/StuntGP-PSP-v1.67.zip) and extract it to the root of your Memory Stick. The game expects `ms0:/PSP/GAME/SGPPLAY/EBOOT.PBP`.
2. If the ZIP contains only the executable, create a `retail` folder next to `EBOOT.PBP`. Copy the `wads` and `meshdata` folders from your PC copy of Stunt GP into it. For example, you should have `retail/wads/sfx.wad`.
3. For music, copy your WAV tracks to `retail/sound/Music/`. Keep the original filenames.
4. Launch **Stunt GP** from the **Game** menu.

When updating, replace `EBOOT.PBP` and keep your `retail` folder. Back up `PSP/SAVEDATA/SGPPSP01` to preserve progress and ghosts.

## Build from source

Run commands in `SGP_PSP` with Python 3.11 or later and a C++23-capable PSPDEV toolchain. On Windows, [common.py](common.py) detects `.tools/pspdev`. For a system installation, set `PSPDEV` and `PSPSDK` and add the toolchain binaries to `PATH`.

```sh
python -B build.py play -j 5
```

This produces `out/play/EBOOT.PBP` and `out/play/SHA256.txt` without requiring game data. Add `--clean` for a full rebuild. The build enables all four optimizations by default. To select a subset, use `--kernels` followed by one or more of `ai`, `contact`, `angles` and `tick`.

## Package the game or run PPSSPP

Both commands below require `../wads/`, `../meshdata/` and all 14 music files in `../sound/Music/` (`Track2.wav` through `Track12.wav` and `Track21.wav` through `Track23.wav`).

| Command | Result |
| --- | --- |
| `python -B run.py play --build --package` | Rebuilds the game and creates `out/play/SGPPLAY.zip` with your game data. |
| `python -B run.py play --build` | Rebuilds the game and launches PPSSPP using `out/memstick-play` as its Memory Stick. |

On Windows, [Play.cmd](Play.cmd) builds the executable if missing and reuses it on later runs. It expects `.tools/PPSSPP/PPSSPPWindows64.exe`. To use another emulator path, pass `--emulator` and the full path to `run.py`. Keep `out/memstick-play` when cleaning build files.

## Refresh generated files

The [engine sources](source), tables and XMB artwork are included. Only run these commands when updating them.

- `python -B import_vita.py` overwrites the [sources](race/sources.txt) and [headers](race/headers.txt) selected from `../SGP_Vita/source`. Keep PSP adaptations in [import_vita.py](import_vita.py) and [race/patch.py](race/patch.py).
- `python -B play/catalog.py` regenerates the catalogue and progression tables from the Vita source tree and WAD files.
- `node xmb/export.mjs` regenerates the icon and background from WAD files using Node.js 22 or later.

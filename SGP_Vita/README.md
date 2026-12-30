# Stunt GP Classic for PS Vita and PlayStation TV

## Install version 1.67

1. Download `StuntGP-Vita-v1.67.vpk` from the [release page](https://github.com/TushkaN-ist/StuntGP_Port/releases/tag/v1.67) and install it with VitaShell. This package uses application ID `SGNP00042` and requires data from your own PC copy of Stunt GP.
2. Create `ux0:/data/StuntGP/retail/`. Copy the folders `wads`, `meshdata`, `game` and `graphics24`, plus `GAME.CFG`, `detail.cfg` and `language.cfg`, directly into it. For example, the boot archive should be at `ux0:/data/StuntGP/retail/wads/boot.wad`.
3. For music, copy your WAV tracks to `sound/Music/` inside the `retail` folder.
4. The first launch needs the SceShaccCg shader compiler. If the module is not already loaded, the game looks for `libshacccg.suprx` in `ur0:/data/` or `ur0:/data/external/`.

When updating, keep `ux0:/data/StuntGP/` for saves, settings and the shader cache. If your game data is already in `ux0:/data/StuntGP/data/retail/`, leave it there.

## Controls

| Action | Button |
|---|---|
| Navigate menus or steer | D-pad or left stick |
| Confirm / Back | Cross / Circle |
| Accelerate / Brake | R / L (R1 / L1 on an external controller) |
| Turbo | Square |
| Perform a stunt | Triangle |
| Pause offline | Start |
| Leave a network race | Hold Start for one second |

Open **Multi Player** for [network races with PSP and Vita players](NETWORK.md). To play on one system with extra controllers, choose **Split Screen**.

## Build from source

On Windows, use Python 3.11 or later and a VitaSDK toolchain with C++23, mathneon, SceGxm and the SceShaccCg weak stub. Run these commands in PowerShell from `SGP_Vita`, adjusting the SDK path if needed.

```powershell
$env:VITASDK = 'C:\vitasdk\vitasdk'
python -B build.py --game-only -j 4
```

The build produces `out/Vita167/SGP_Vita_game.vpk`, the same package type as the release. To also build `SGP_Vita_full.vpk` (`SGNP00041`) with your own game data, run the following command with the path to your PC installation.

```powershell
python -B build.py --retail 'C:\Games\StuntGP' -j 4
```

Without `--retail`, the full build reads game data from the parent of `SGP_Vita`. It adjusts the packaged copy of `GAME.CFG` and leaves the original intact.

Builds are incremental by default. Use `--clean` after changing the SDK, `-j 2` to reduce memory use or `--individual` to compile each source separately. The source lists live in `source/manifest/`.

Run `python -B export_source.py` to create `out/Vita167/SGP_Vita_Source.zip` with the source, build scripts, documentation and relay server.

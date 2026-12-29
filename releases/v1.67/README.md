This release supports **PS Vita, PlayStation TV and PSP**. Download the package for your system and use the game data from your own PC installation of Stunt GP. The packages do not include game data or music.

## PS Vita and PlayStation TV

1. Install `StuntGP-Vita-v1.67.vpk` with VitaShell. The application ID is `SGNP00042`.
2. Create `ux0:/data/StuntGP/retail/`. Copy the folders `wads`, `meshdata`, `game` and `graphics24` into it, along with `GAME.CFG`, `detail.cfg` and `language.cfg`. Keep the original folder structure.
3. Before the first launch, make sure the SceShaccCg shader compiler is available. If it is not already loaded, the game looks for `libshacccg.suprx` in `ur0:/data/` or `ur0:/data/external/`.

If your data is already in `ux0:/data/StuntGP/data/retail/`, you can leave it there.

## PSP

1. Extract `StuntGP-PSP-v1.67.zip` to the root of your Memory Stick. Check that the executable is at `ms0:/PSP/GAME/SGPPLAY/EBOOT.PBP`.
2. Create `ms0:/PSP/GAME/SGPPLAY/retail/` and copy the `wads` and `meshdata` folders into it. For example, the sound effects file should be at `ms0:/PSP/GAME/SGPPLAY/retail/wads/sfx.wad`.
3. Start **Stunt GP** from the **Game** menu. For multiplayer, set **Frame Rate** to **30 FPS** and **Car Detail** to **Low**.

When updating, replace `EBOOT.PBP` and keep your existing `retail` folder and `PSP/SAVEDATA/SGPPSP01` saves.

## Optional music

On either system, copy the original WAV tracks into `sound/Music/` inside the platform’s `retail` folder. Keep the original filenames.

## Multiplayer

Choose **Multi Player → Exhibition** for races with 2–6 players across PSP and Vita. Use Ad Hoc (SGPN v5), Internet Direct or Internet Relay (SGPN v4). Make sure everyone uses compatible builds.

## Source revisions

The `v1.67` tag on `main` combines [Vita 52c7826](https://github.com/TushkaN-ist/StuntGP_Port/tree/52c78266ecdcf85a881951e708f9ece736d08c2e) and [PSP 614b5e9](https://github.com/TushkaN-ist/StuntGP_Port/tree/614b5e972ff9eab34f79cd31222bbd993188cdb2).

## SHA-256

```text
4cd265555b8cbd3b4f57c4708b51e334eca14ef349edf80b5191745ba8ce3177  StuntGP-Vita-v1.67.vpk
a2964009cc9f0a1913f6e3347b73dd03a4b5ae7c07578ccb3daf71500b7803cb  StuntGP-PSP-v1.67.zip
```

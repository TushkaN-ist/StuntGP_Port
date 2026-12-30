# Stunt GP for PS Vita and PlayStation TV

[Installation, controls and build guide](SGP_Vita/README.md) · [Multiplayer](SGP_Vita/NETWORK.md) · [Download v1.67](https://github.com/TushkaN-ist/StuntGP_Port/releases/tag/v1.67)

The `Vita` branch contains the Vita port and the engine shared with the Web build. To build the VPK, install Python 3.11 or later and [set up VitaSDK](SGP_Vita/README.md#build-from-source). Run this command from the repository root.

```sh
python -B SGP_Vita/build.py --game-only
```

The build produces `SGP_Vita/out/Vita167/SGP_Vita_game.vpk`. To play, install the VPK and copy the game data from your PC installation to `ux0:/data/StuntGP/retail/`.

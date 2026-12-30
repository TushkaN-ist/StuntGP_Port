# Stunt GP for PSP

[Installation and build guide](SGP_PSP/README.md) · [Controls](SGP_PSP/PLAY.md) · [Multiplayer](SGP_PSP/NETWORK.md) · [Download v1.67](https://github.com/TushkaN-ist/StuntGP_Port/releases/tag/v1.67)

The `PSP` branch contains the PSP port and its engine sources. To build the executable, install Python 3.11 or later and PSPDEV with C++23 support. Run this command from the repository root.

```sh
python -B SGP_PSP/build.py play
```

The build produces `SGP_PSP/out/play/EBOOT.PBP`. To play, copy the game data from your PC installation as described in the [installation guide](SGP_PSP/README.md).

Only developers refreshing the engine or regenerating the tables need `SGP_Vita/source` from the [Vita branch](https://github.com/TushkaN-ist/StuntGP_Port/tree/Vita/SGP_Vita/source).

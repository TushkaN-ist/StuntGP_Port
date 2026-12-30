# Stunt GP for the web

[Setup and controls](SGP_Web/README.md) · [Multiplayer](SGP_Web/README.md#multiplayer) · [Build guide](SGP_Web/README.md#build-from-source)

The `Web` branch includes the Vita engine sources and the [multiplayer relay](SGP_PSP/relay.py). To build locally, install Python 3.11 or later, set up Emscripten and copy the required files from your PC installation following the build guide.

Run these commands from the repository root to build the site and open it in your browser.

```sh
python -B SGP_Web/build.py --package
python -B SGP_Web/serve.py --open
```

The server opens [the game](http://127.0.0.1:8768/) on this computer. The ZIP in `SGP_Web/out/` includes your local game data. Keep it private.

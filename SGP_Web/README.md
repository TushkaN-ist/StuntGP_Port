# Stunt GP for the web

## Start the game

Use a browser with WebAssembly, WebGL 2 and hardware acceleration. Install Python 3.11 or later and make sure `python` is on your `PATH`.

If you have a packaged build, extract the entire ZIP. On Windows, run **Play.cmd**. On other systems, run the following command in the folder containing `serve.py`.

```sh
python -B serve.py --open
```

Open [the local game](http://127.0.0.1:8768/) if the browser does not open automatically. Keep the server running while you play. Press Ctrl+C in the server window to stop it. Press a key or tap the page to enable sound.

## Controls

Select **Controls** above the game or **Options → Controls** in the game. On a phone in landscape mode, tap the information icon. Hints follow the last device you used.

| Action | Keyboard and mouse | Standard gamepad |
| --- | --- | --- |
| Navigate menus | Arrow keys, WASD or mouse wheel | Left stick or D-pad |
| Confirm | Left-click, Enter, Space or Z | A |
| Back | Right-click or Esc | B |
| Accelerate / brake | W / S or ↑ / ↓ | RT / LT |
| Steer | A / D or ← / → | Left stick |
| Turbo / stunt | Space / Shift | X / Y |
| Shift gear | Z | A |
| Change view / reset car | C / R | D-pad up / View |
| Pause offline | Enter or Esc | Start |
| Leave a network race | Hold Enter for one second | Hold Start for one second |

Press **M** to toggle sound and **F** to toggle fullscreen. To choose a car or track with the mouse, click either side of the preview to browse and the center to confirm. Type initials with A–Z, correct them with Backspace and confirm with Enter.

On a touchscreen, tap a menu item or swipe to move the selection. Steer with the arrows on the left and use the pedals on the right. Slide between arrows to change direction. **Turbo** also accelerates. Hold the exit button for one second to leave a network race.

In the air, accelerate or brake to tilt the car and steer to spin. With manual gears, hold the accelerator while shifting to shift up. Release it before shifting to shift down.

## Display and saves

The default **2×** resolution is 1920 × 1088. Choose **1×** for better performance or **3×** or **4×** for more detail. Changing resolution restarts the game, so save first.

The game saves progress and settings in IndexedDB. Return to the same browser profile, protocol, hostname and port to keep your progress. Private windows and clearing site data can discard saves.

## Multiplayer

1. On a trusted local network, start one server on the host computer.

   ```sh
   python -B serve.py --bind 0.0.0.0 --port 8768
   ```

2. Open the host’s address on each device, for example `http://192.168.1.10:8768/`. Replace the example address with the host's LAN address.
3. Choose **Multi Player → Web Relay**. One player selects **Host** and the others select **Join**. Use the same six-digit room code (`000001`–`999999`). Choose a car and select **Ready**.

Keep the game tab visible. Browsers can suspend background tabs. If a player disconnects in a two-player race, the remaining player can finish against a CPU driver. Players cannot rejoin a race in progress.

The server listens on localhost by default. To accept compatible PSP and Vita clients using **Internet Relay**, add `--udp-port 27317` to the LAN command. The server provides no authentication or encryption.

## Build from source

Use the `Web` branch with Emscripten 6.0.9. On Windows, run `tools/setup-emsdk.ps1` from the repository root or set `EMSDK` to an existing SDK. The build uses the bundled Vita engine sources and `SGP_PSP/relay.py`.

Copy `wads`, `meshdata`, `game`, `graphics24`, `GAME.CFG`, `detail.cfg` and `language.cfg` from your PC copy of Stunt GP into the repository root. For music, add `sound/Music/` with the original WAV tracks. Run the following command from the repository root.

```sh
python -B SGP_Web/build.py --package
```

The build writes the site to `SGP_Web/out/site/` and the ZIP and SHA-256 checksum to `SGP_Web/out/`. The ZIP includes your game data. For local development, run `python -B SGP_Web/serve.py --open` after building.

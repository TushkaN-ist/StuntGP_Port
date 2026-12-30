# Multiplayer on PSP

[Installation](README.md) · [Controls](PLAY.md)

**Multi Player** supports Exhibition races for 2–6 players across PSP and PS Vita. Use compatible builds on all devices. Seasons, records, money and unlocks stay in single player.

## Choose a connection

Use the same connection type, six-digit room code (`000001`–`999999`) and UDP port (default `27317`) on every device. For either Internet mode, select a working Wi-Fi profile saved on each PSP.

| Connection | Setup |
| --- | --- |
| Ad Hoc (SGPN v5) | Turn on WLAN and use the same Ad Hoc channel or automatic channel selection. No access point is required. |
| Internet Direct (SGPN v4) | On the same network, guests enter the host’s displayed IPv4 address. Over the Internet, use the host’s public IPv4 address and forward the chosen UDP port to the host PSP. |
| Internet Relay (SGPN v4) | Everyone, including the host, enters the IPv4 address and UDP port of the same relay server. Use this if the host cannot accept inbound connections. |

## Start a race

1. Open **Multi Player**. Use ↑ / ↓ to choose a setting and × to edit. For numbers, move between digits with ← / → and change them with ↑ / ↓. Press × to confirm or ○ to cancel.
2. One player selects **Host** and sets **Max Players**, including the host. Others select **Join**. The host presses Start to create the room, then guests press Start to join.
3. Each player picks a car under **Vehicle**. The host sets the track, distance and opponents under **Track**. To race with two people and four CPU cars, set **Max Players** to **2** and add four opponents.
4. Select **Ready** to confirm or select it again to cancel. Loading starts as soon as at least two people are connected and everyone is ready. Leave one player unready while waiting for friends. Changing race settings resets readiness.

If the room is full or a race is in progress, the game keeps trying to join. Press ○ to change rooms.

## During the race

Network races cannot be paused. Hold Start for one second to leave. Once the first human driver finishes, the others have 60 seconds to finish.

- If a guest leaves, the CPU takes over the car and keeps its position and lap count. A lost connection usually takes 2.5 seconds to detect.
- If the host leaves and several people remain, only **Ad Hoc** can transfer hosting to the remaining player with the lowest number.
- If just one person remains, the race continues locally against CPU cars in all three modes.

These rules apply once the race is running. On the results screen, press × to return to network setup or ○ to return to the main menu.

## Run a relay

Run [relay.py](relay.py) on a computer reachable by all players. Replace the example address with the server’s local IPv4 address and choose a shared room code.

```sh
python -B relay.py --bind 192.168.1.25 --port 27317 --room 123456
```

By default, the relay listens only on `127.0.0.1`. The room code separates races but does not authenticate players. Traffic is unencrypted. Restrict access to your group.

## Save connection settings

Menu changes last until you exit. To set defaults, save an ASCII file named `net.ini` next to `EBOOT.PBP`. Set `mode` to `adhoc`, `direct` or `relay`. Choose **Host** or **Join** in the game.

```ini
mode=direct
players=6
ip=192.168.1.25
port=27317
profile=1
room=123456
smooth=4
```

The host controls **Smoothing** (2–12 steps, default 4). Lower values correct other cars’ positions faster but can make movement look jerky.

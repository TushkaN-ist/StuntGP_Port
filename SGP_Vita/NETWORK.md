# Stunt GP multiplayer on PS Vita and PSP

**Multi Player** supports Exhibition races for 2–6 people, with one driver per system. Use the [version 1.67 packages](https://github.com/TushkaN-ist/StuntGP_Port/releases/tag/v1.67) on all consoles. For local play on one Vita or PlayStation TV with extra controllers, choose **Split Screen**.

## Choose a connection

All players must select the same mode, six-digit room code and port. The defaults are `000001` and `27317`.

| Mode | Setup |
|---|---|
| **Ad Hoc** (SGPN v5) | For nearby devices, enable Wi-Fi on Vita and WLAN on PSP. Accept the system prompt on Vita. Use automatic channel selection or the same Ad Hoc channel on all devices. |
| **Internet Direct** (SGPN v4) | On a LAN, guests enter the host's IPv4 address shown in the lobby. For remote guests, forward the UDP port to the host console and give guests the public IPv4 address. |
| **Internet Relay** (SGPN v4) | Everyone, including the host, enters the same relay server's IPv4 address and UDP port. This works when players cannot forward ports on their own networks. |

For either internet mode, connect the Vita to Wi-Fi in system settings or select a saved network profile on PSP.

## Start a race

1. Open **Multi Player** and choose the connection mode. On Vita, press Cross to edit an address, port or room code. Select a digit with Left or Right and change it with Up or Down. Press Cross to confirm or Circle to cancel.
2. One player selects **Host**, sets **Max Players** and chooses **Create Room**. Everyone else selects **Join** and **Join Room**.
3. Choose a car under **Vehicle**. The host sets the circuit, laps and AI opponents under **Track**. The grid has six slots. For two people and four AI opponents, set **Max Players** to **2**.
4. Select **Ready**. Loading starts as soon as at least two people are present and everyone in the room is ready. To wait for friends, leave one player unready. Changing the track or race rules resets everyone's ready status.

If a room is full or a race has started, leave the search running to retry automatically. On Vita, press Circle to change rooms.

## Finishing and disconnects

Hold **Start** for one second to leave a race. When a guest disconnects, the AI takes over their car. If only one player remains, they can finish locally against the AI in any mode, even if the host left.

If the host leaves an **Ad Hoc** race with at least two other drivers still connected, the player with the lowest remaining number becomes the host. This handover only works during a race.

After the first finish, the remaining drivers have up to 60 seconds to finish. On the Vita results screen, press Cross to return to the room or Circle to choose another connection.

## Run a relay

Use Python 3 on a computer that can receive UDP traffic from the players. From the directory containing `relay.py`, run the command below. In the repository, the script is in `SGP_PSP/`. In Vita build output and standalone source archives, it sits beside this guide.

```powershell
python -B relay.py --bind 192.168.1.50 --port 27317 --room 123456
```

Replace `192.168.1.50` with the server's local IPv4 address. Players outside the LAN need the server's reachable public address. Without `--bind`, the relay accepts only local connections. Restrict access to the players you trust. Room codes separate races but do not authenticate players.

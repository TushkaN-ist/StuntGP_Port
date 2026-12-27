"""Forward Stunt GP two-to-six-player race datagrams. Python 3, no dependencies.

python -B relay.py --bind 127.0.0.1 --port 27317 --room 123456
python -B relay.py --drop-every 7 --lag-ms 25
python -B relay.py --lag-ms 75 --jitter-ms 35 --drop-every 15 --drop-burst 3

The default listener is local. For a private Internet game use an explicit
IPv4 bind address and allow the UDP port for the participating players.
Room numbers and session IDs separate races. They do not authenticate users.
"""
import argparse
from collections import deque
from dataclasses import dataclass, field
import heapq
import ipaddress
import random
import select
import socket
import struct
import time

# SGPN v4, see play/network.cpp. The host chooses each guest's seat and
# publishes the grid, including AI. Each guest uploads only its own car.
HEADER = struct.Struct("<4s4B3I8B2I6I6B2x")
HELLO, READY, DRIVE, FINISH, LEAVE, BUSY = range(1, 7)
LOCKED = 1
CONFIRMED = 2
GUEST_READY = 4
MAX_PLAYERS = 6
MAX_ROOMS = 64
CAR_BYTES = 160
MAX_PACKET = HEADER.size + CAR_BYTES*MAX_PLAYERS


@dataclass
class Seat:
    address: tuple
    car: int
    last: float
    sequence: int = 0
    announced: bool = False
    offers: set = field(default_factory=set)
    sent: dict = field(default_factory=dict)
    finished: bool = False


@dataclass
class Room:
    # Indexed by sender ID. The host is the only source of roster order.
    seats: dict = field(default_factory=dict)
    host: int = 0
    setup: tuple = ()
    roster: tuple = ()
    revision: int = 0
    departed: deque = field(default_factory=lambda: deque(maxlen=12))
    notified: set = field(default_factory=set)
    locked: bool = False
    driving: bool = False
    bots: int = 0  # Bits in the original, locked network roster, excluding CPU slots.
    closing: float = 0

    def active(self):
        if not self.locked:
            return self.seats
        if not self.bots:
            return self.roster
        return tuple(sender for i, sender in enumerate(self.roster) if not self.bots & (1 << i))

    def finished(self):
        return self.locked and all(self.seats[i].finished for i in self.active())

    def reusable(self):
        # A waiting spectator retries even during the FINISH exchange. It
        # must not discard the host's delayed confirmation to a racer.
        return (self.closing or self.finished()) and all(
            i == self.host or i in self.notified for i in self.active())

    def expired(self, now):
        if self.closing:
            return now >= self.closing
        if self.finished():
            timeout = 2
        else:
            timeout = 12 if self.driving else 60  # leave time to load the track
        return any(now-self.seats[i].last >= timeout for i in self.active())


class Relay:
    def __init__(self, send, room=None, drop_every=0, lag_ms=0, jitter_ms=0, drop_burst=1):
        self.send = send
        self.only = room
        self.drop_every = drop_every
        self.drop_burst = drop_burst
        self.lag = lag_ms / 1000.0
        self.jitter = jitter_ms / 1000.0
        self.random = random.Random(0)
        self.rooms = {}
        self.addresses = {}
        self.queue = []
        self.serial = 0
        self.rates = {}
        self.reset = 0
        self.forwarded = self.dropped = 0

    def close(self, number):
        room = self.rooms.pop(number)
        for sender in room.active():
            del self.addresses[room.seats[sender].address]

    def remove_guest(self, room, sender):
        guest = room.seats.pop(sender)
        del self.addresses[guest.address]
        if guest.announced:
            room.departed.append(sender)  # ignore an old discovery after LEAVE
        for seat in room.seats.values():
            seat.sent.pop(sender, None)

    def deliver(self, data, address):
        try:
            self.send(data, address)
            self.forwarded += 1
            return True
        except OSError:
            self.dropped += 1
            return False

    def pump(self, now):
        if now >= self.reset:
            self.rates.clear()
            self.reset = now+1
            for number, room in list(self.rooms.items()):
                # Losing a guest in the editable lobby must leave the host
                # and the other drivers connected. The host renumbers seats.
                if room.host and not room.locked:
                    for sender, seat in list(room.seats.items()):
                        if sender != room.host and now-seat.last >= 12:
                            self.remove_guest(room, sender)
                if room.expired(now):
                    self.close(number)
        while self.queue and self.queue[0][0] <= now:
            _, _, number, room, sender, target, recipient, data, final = heapq.heappop(self.queue)
            if self.rooms.get(number) is room and room.seats.get(target) is recipient:
                # Jitter can leave pre-takeover uploads and old host grids
                # queued, even after a retired address has joined another room.
                if room.bots and (sender not in room.active() or
                                  (sender == room.host and data[27] != room.bots)):
                    continue
                if self.deliver(data, recipient.address) and final:
                    # Permit reuse only after the final packet for this
                    # host/guest pair leaves the queue in either direction.
                    room.notified.add(sender if target == room.host else target)
        return min(.25, self.queue[0][0]-now) if self.queue else .25

    def receive(self, data, address, now):
        if not HEADER.size <= len(data) <= MAX_PACKET:
            return
        (magic, version, kind, side, players, number, sender, host, car, track, laps,
         cpu, skill, smoothing, flags, bots, tick, signature, *roster) = HEADER.unpack_from(data)
        if (magic != b"SGPN" or version != 4 or any(data[66:68]) or not sender or
                not HELLO <= kind <= LEAVE or not 1 <= car <= 20 or not 1 <= number <= 999999 or
                (self.only and number != self.only)):
            return
        unassigned = side == MAX_PLAYERS
        if unassigned:
            if kind != HELLO or players or host or tick or flags:
                return
        elif not 2 <= players <= MAX_PLAYERS or side >= players or not host:
            return
        driving = kind in (DRIVE, FINISH)
        if driving:
            cars = players+cpu if side == 0 else 1
            if not tick or len(data) != HEADER.size + CAR_BYTES*cars:
                return
            # The first car belongs to the sender. Other rows may still be
            # empty on the host while the first guest packets are in flight.
            if tick != struct.unpack_from("<I", data, HEADER.size)[0] or (kind == DRIVE and signature):
                return
        elif len(data) != HEADER.size or (kind != HELLO and (tick or signature)):
            return
        locked = bool(flags & LOCKED)
        # Byte 27 was zero in the original v4 format. The host can replace
        # guests only while at least one other human remains on the grid.
        if bots and (side or kind not in (DRIVE, FINISH, LEAVE) or not locked or players < 3 or
                     bots & 1 or bots >> players or bots == (1 << players) - 2):
            return
        starting = unassigned
        if side == 0:
            ids, models = tuple(roster[:6]), tuple(roster[6:])
            if (sender != host or not 1 <= track <= 24 or laps not in (3, 5, 9) or
                    players+cpu > 6 or skill > 2 or not 2 <= smoothing <= 12 or
                    ids[0] != host or models[0] != car or any(ids[players:]) or any(models[players:])):
                return
            if kind == HELLO:
                # Bits 2..7 are the host's per-seat ready lights. Bit 1
                # belongs to the end-of-race confirmation, never a hello.
                if not tick or signature or flags & CONFIRMED or any(
                        flags & (GUEST_READY << i) and not peer for i, peer in enumerate(ids)):
                    return
            elif flags not in (0, 1, 3) or (kind != LEAVE and not locked):
                return
            ids = ids[:players]
            if (len(set(ids)-{0}) != sum(bool(i) for i in ids) or (locked and not all(ids)) or
                    any(bool(i) != bool(model) or model > 20 for i, model in zip(ids, models))):
                return
            starting = kind == HELLO and not locked and not any(ids[1:])
        elif sender == host or any((track, laps, cpu, skill, smoothing)) or any(roster):
            return
        elif kind == HELLO:
            if flags not in (0, GUEST_READY) or not signature or (not unassigned and not tick):
                return
        elif flags:
            return

        # Allow six clients behind one NAT. Limit queued fan-out and the
        # number of active source IPs as well as the number of rooms.
        ip = address[0]
        if ip not in self.rates and len(self.rates) >= MAX_ROOMS*MAX_PLAYERS:
            return
        self.rates[ip] = self.rates.get(ip, 0)+1
        if self.rates[ip] > MAX_PLAYERS*128 or len(self.queue) > 16384-MAX_PLAYERS:
            return
        room = self.rooms.get(number)
        binding = self.addresses.get(address)
        if binding and binding[0] != number:
            return
        # A rematch gets fresh sender IDs even when the OS reuses a UDP
        # port. Keep forwarding FINISH retries until a new lobby actually
        # arrives. Delayed packets for the old Room cannot cross generations.
        if room and starting and sender not in room.seats and room.reusable():
            self.close(number)
            room = None
        elif binding and binding[1] != sender:
            return
        if room is None:
            if not starting or len(self.rooms) >= MAX_ROOMS:
                return
            room = Room()
        if room.closing and kind != LEAVE:
            return
        seat = room.seats.get(sender)
        if seat:
            if room.bots and sender not in room.active():
                return
            if seat.address != address or (side == 0) != (room.host == sender):
                return
            if (room.locked or kind != HELLO) and seat.car != car:
                return
        elif not starting:
            return
        if side == 0:
            setup = (players, track, laps, cpu, skill, smoothing)
            if (room.host and room.host != host) or (bots and not room.locked):
                return
            if room.locked:
                if (not locked or ids != room.roster or setup != room.setup or
                        room.bots & ~bots or
                        (kind == HELLO and tick != room.revision) or
                        any(room.seats[i].car != model for i, model in zip(ids, models))):
                    return
                # Retain sender IDs and models for subsequent grid checks.
                # Release only newly retired addresses, exactly once.
                if bots != room.bots:
                    for i, peer in enumerate(ids):
                        if (bots ^ room.bots) & (1 << i):
                            del self.addresses[room.seats[peer].address]
                    room.bots = bots
            elif room.host:
                # The host bumps the revision for roster or setup edits.
                # Car and ready changes keep the current revision. Locking
                # may drop the trailing open slots from the capacity.
                if ((kind == HELLO and tick < room.revision) or smoothing != room.setup[-1] or
                        (players != room.setup[0] and not (locked and players < room.setup[0]))):
                    return
                if (kind != HELLO or tick == room.revision) and (setup[1:] != room.setup[1:] or
                        ids != room.roster[:players] or any(room.roster[players:])):
                    return
            if not room.locked:
                # Only a registered guest can offer a car. Multiple edits
                # can cross a new host revision before the last one arrives.
                for i, model in zip(ids[1:], models[1:]):
                    if i and (i not in room.seats or model not in room.seats[i].offers):
                        return
                # Before the first host hello up to five guests may already
                # be waiting. After filling the grid, release any surplus.
                for i in list(room.seats):
                    if i not in ids and (i in room.roster or all(ids)):
                        self.remove_guest(room, i)
                for i, model in zip(ids[1:], models[1:]):
                    if i:
                        room.seats[i].announced = True
                        if locked:
                            room.seats[i].car = model
                room.host, room.setup, room.roster = host, setup, ids
                if kind == HELLO:
                    room.revision = tick
                room.locked = locked
        elif unassigned:
            if sender in room.departed:
                return
            limit = room.setup[0] if room.host else MAX_PLAYERS-1
            if not seat and (room.locked or len(room.seats) >= limit):
                # Only a well-formed discovery gets a same-size response.
                # No registration, fan-out or address supplied by the packet.
                self.deliver(data[:5] + bytes([BUSY]) + data[6:], address)
                return
            if seat and (room.locked or seat.announced):
                return  # delayed discovery from an already seated guest
        elif (host != room.host or players != room.setup[0] or room.roster[side] != sender or
              (kind == HELLO and tick != room.revision) or
              (kind not in (HELLO, LEAVE) and not room.locked)):
            return

        if side and kind == HELLO and seat and (signature < seat.sequence or
                (signature == seat.sequence and car != seat.car)):
            return
        if not seat:
            seat = room.seats[sender] = Seat(address, car, now)
            self.rooms[number] = room
            self.addresses[address] = (number, sender)
        if kind == HELLO:
            seat.car = car
            seat.sequence = signature
            if side:
                seat.offers.add(car)  # at most the 20 valid cars
        seat.last = now
        seat.finished |= kind == FINISH
        room.driving |= driving
        if not room.host:
            return  # guests may arrive first and repeat their hello
        # With one guest left, either driver can end the network session.
        # A guest whose host vanished continues locally without an ACK.
        # In larger races the host can replace a departing guest with AI.
        last_leave = kind == LEAVE and (side == 0 or
                                        (room.locked and room.driving and len(room.active()) == 2))
        if last_leave and not room.closing:
            room.closing = now + self.lag + self.jitter + 1
        final = last_leave or (side == 0 and kind == FINISH and flags & CONFIRMED)
        targets = [room.host] if side else room.active()
        for recipient in targets:
            if recipient == sender:
                continue
            # Count losses per link. A global counter dropping every fifth
            # packet would permanently starve one of five guests.
            count = seat.sent[recipient] = seat.sent.get(recipient, 0) + 1
            if self.drop_every and count >= self.drop_every and count % self.drop_every < self.drop_burst:
                self.dropped += 1
                continue
            # Reordering is intentional when jitter exceeds a send interval.
            # The serial preserves FIFO order when delivery times are equal.
            delay = self.lag
            if self.jitter:
                delay = max(0, delay+self.random.uniform(-self.jitter, self.jitter))
            self.serial += 1
            heapq.heappush(self.queue, (now+delay, self.serial, number, room, sender,
                                        recipient, room.seats[recipient], data, final))
        if kind == LEAVE and side and not room.locked:
            self.remove_guest(room, sender)


def serve(sock, service, stopping=lambda: False):
    while not stopping():
        timeout = service.pump(time.monotonic())
        if select.select([sock], [], [], timeout)[0]:
            try:
                # Windows raises WSAEMSGSIZE on a truncated datagram.
                # Read a whole UDP packet before validating its size.
                data, address = sock.recvfrom(65535)
            except (BlockingIOError, ConnectionResetError, ConnectionRefusedError):
                continue
            service.receive(data, address, time.monotonic())


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--bind", type=ipaddress.IPv4Address, default="127.0.0.1")
    p.add_argument("--port", type=int, default=27317)
    p.add_argument("--room", type=int, help="Accept only this room (1..999999)")
    p.add_argument("--drop-every", type=int, default=0, help="Discard every Nth packet in each direction")
    p.add_argument("--drop-burst", type=int, default=1, help="Consecutive drops starting at every Nth packet")
    p.add_argument("--lag-ms", type=int, default=0, help="One-way delay, 0..1000 ms")
    p.add_argument("--jitter-ms", type=int, default=0, help="Uniform delay variation +/- J ms, floored at zero")
    args = p.parse_args()
    if not 1024 <= args.port <= 55535 or (args.room is not None and not 1 <= args.room <= 999999):
        p.error("Use a PSP port from 1024 to 55535 and room from 1 to 999999")
    if not 0 <= args.lag_ms <= 1000 or not 0 <= args.jitter_ms <= 1000:
        p.error("Use lag and jitter from 0 to 1000 ms")
    if not 1 <= args.drop_burst <= (args.drop_every or 1):
        p.error("Use a nonnegative drop interval and a burst length between 1 and that interval")
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.bind((str(args.bind), args.port))
        sock.setblocking(False)
        service = Relay(sock.sendto, args.room, args.drop_every, args.lag_ms, args.jitter_ms, args.drop_burst)
        print(f"SGPN v4 UDP {args.bind}:{args.port} room={args.room or 'any'} "
              f"lag_ms={args.lag_ms} jitter_ms={args.jitter_ms} "
              f"drop_every={args.drop_every} drop_burst={args.drop_burst}", flush=True)
        try:
            serve(sock, service)
        except KeyboardInterrupt:
            print(f"Forwarded {service.forwarded}, dropped {service.dropped}")


if __name__ == "__main__":
    main()

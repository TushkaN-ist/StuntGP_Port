#pragma once

// Single PSP datagram link. All calls belong to the game thread.
namespace sgplink {
// IPv4 is required for a direct client and both ends of a relay session.
bool open(bool adhoc,bool host,const char *ipv4,unsigned port,unsigned profile,bool relay);
int poll(); // 0 associating, 1 ready to exchange datagrams, -1 failed
bool send(const void *data,unsigned bytes);
int receive(void *data,unsigned capacity); // 0 empty, >0 bytes, -1 fatal
// Host only. Best-effort unicast to the last receive() source before the next read.
bool reply(const void *packet,unsigned bytes);
// Bind the source of a validated hello or check a packet from that seat.
bool accept_peer(unsigned seat);
bool matches(unsigned seat);
// Compact host guest slots 1..5 in the same order as the lobby.
void remove_peer(unsigned slot);
// Direct race only. Disable dropped peers without renumbering live seats.
void exclude(unsigned inactive_mask);
// Locked Ad Hoc grid only. Network seat numbers survive a change of host.
struct Routes { unsigned char mac[6][6]{}; };
static_assert(sizeof(Routes)==36);
bool export_routes(Routes &out,unsigned players);
bool import_routes(const Routes &in,unsigned players,unsigned local);
bool migrate(unsigned leader,unsigned inactive_mask);
// Allocate once per new connection. Retain the ID through the race.
unsigned session_id();
void close();
const char *status();
}

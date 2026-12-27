// One binary WebSocket message per SGPN v4 datagram. The same-origin
// relay owns all routing, including discovery, seating and busy replies.
#include "vita_net_link.hpp"
#include <emscripten.h>

namespace sgplink {
namespace {
EM_JS(unsigned, connect_socket, (), {
    try {
        const url = new URL('/relay', location.href);
        url.protocol = location.protocol === 'https:' ? 'wss:' : 'ws:';
        const socket = new WebSocket(url);
        const inbox = [];
        socket.binaryType = 'arraybuffer';
        socket.onmessage = event => {
            const data = event.data;
            if (!(data instanceof ArrayBuffer) || data.byteLength < 68 || data.byteLength > 1028)
                return;
            // Bound the backlog if a tab is throttled during a race.
            if (inbox.length >= 128) inbox.shift();
            inbox.push(new Uint8Array(data));
        };
        Module['sgpLink'] = {socket, inbox};
        return crypto.getRandomValues(new Uint32Array(1))[0] || 1;
    } catch (e) {
        return 0;
    }
});

EM_JS(int, socket_state, (), {
    const link = Module['sgpLink'];
    if (!link || link.socket.readyState >= WebSocket.CLOSING) return -1;
    return link.socket.readyState === WebSocket.OPEN ? 1 : 0;
});

EM_JS(int, socket_send, (const void *data, unsigned bytes), {
    const link = Module['sgpLink'];
    if (!link || link.socket.readyState !== WebSocket.OPEN) return 0;
    // Drop stale snapshots under backpressure as on the handheld UDP link.
    if (link.socket.bufferedAmount < 65536)
        link.socket.send(HEAPU8.slice(data, data + bytes));
    return 1;
});

EM_JS(int, socket_receive, (void *data, unsigned capacity), {
    const link = Module['sgpLink'];
    if (!link) return -1;
    const packet = link.inbox.shift();
    if (!packet) return link.socket.readyState === WebSocket.OPEN ? 0 : -1;
    if (packet.length > capacity) return 0;
    HEAPU8.set(packet, data);
    return packet.length;
});

EM_JS(void, disconnect_socket, (), {
    const link = Module['sgpLink'];
    if (link) {
        link.socket.onmessage = null;
        link.socket.close();
        Module['sgpLink'] = null;
    }
});

unsigned id;
double started;
bool candidate;
}

bool open(bool adhoc, bool, const char *, unsigned, unsigned, bool relay) {
    close();
    if (adhoc || !relay) return false;
    started = emscripten_get_now();
    id = connect_socket();
    return id != 0;
}
int poll() {
    const int state = socket_state();
    return !state && emscripten_get_now() - started > 15000 ? -1 : state;
}
bool send(const void *data, unsigned bytes) {
    return data && bytes >= 68 && bytes <= 1028 && socket_send(data, bytes);
}
int receive(void *data, unsigned capacity) {
    const int bytes = data ? socket_receive(data, capacity) : -1;
    candidate = bytes > 0;
    return bytes;
}
bool matches(unsigned seat) { return candidate && seat < 6; }
bool accept_peer(unsigned seat) { return matches(seat); }
bool reply(const void *, unsigned) { return false; }
void remove_peer(unsigned) {}
void exclude(unsigned) {}
bool export_routes(Routes &, unsigned) { return false; }
bool import_routes(const Routes &, unsigned, unsigned) { return false; }
bool migrate(unsigned, unsigned) { return false; }
unsigned session_id() { return id; }
void close() {
    disconnect_socket();
    id = 0;
    candidate = false;
}
const char *status() {
    switch (poll()) {
    case 0: return "CONNECTING TO RELAY...";
    case 1: return "WEB RELAY";
    default: return "RELAY UNAVAILABLE";
    }
}
} // namespace sgplink

bool sgplink::dialog_active() noexcept { return false; }

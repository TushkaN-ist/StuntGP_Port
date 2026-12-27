"""Adapt Vita input and transport at build time without changing the console tree."""
from pathlib import Path
from . import hints


def menu(text):
    def replace(start, end, new):
        nonlocal text
        begin = text.index(start)
        finish = text.index(end, begin)
        text = text[:begin] + new + text[finish:]

    # Keep wire protocol IDs intact (relay=2) and present only available
    # methods. Split screen remains the native Vita child page.
    text = text.replace('"AD HOC", "INTERNET DIRECT", "INTERNET RELAY"', '"", "", "WEB RELAY"')
    text = text.replace("for (unsigned i = 0; i <= split;", "for (unsigned i = relay; i <= split;")
    text = text.replace("149 + i * 44", "193 + (i-relay) * 44")
    text = text.replace("480 + 160 * i", "480 + 160 * (i-relay)")
    replace('        const char *tips[]{"PLAY NEARBY', '        footer("X', '''\
        const char *tip = menu.row == relay ? "PLAY THROUGH THE WEB RELAY" :
                          local ? "PLAY ON THIS SYSTEM" : "CONNECT A SECOND CONTROLLER";
        label(320, 357, tip, white, 505, 1.25f);
''')
    text = text.replace("m.row = cycle(m.row, event == 11 || event == 13 ? -1 : 1, 4);",
                        "m.row = m.row == split ? unsigned(relay) : split;")

    # The WebSocket endpoint always follows the origin serving the game.
    text = text.replace("room, address, port, smoothing", "room, smoothing")
    replace("    case address: return options.link", "    default: return true;", "")
    replace("        if (m.row == address) {", "        if (!m.error) m.digits[0]", '''\
        const auto code = number(0, 6);
        if (!code) m.error = "ROOM MUST BE 000001 TO 999999";
        else options.room = code;
''')
    replace("    case room: case port: case address:", "    case smoothing:", '''\
    case room:
        m.cursor = 0;
        std::snprintf(m.digits, sizeof m.digits, "%06u", o.room);
        break;
''')
    replace('            std::snprintf(buf, sizeof buf, "%u.%u.%u.%u"',
            '            std::snprintf(buf, sizeof buf, "%u TICKS', "")
    text = text.replace("row(role, 121", "row(role, 137").replace("row(players, 158", "row(players, 188")
    text = text.replace("row(room, 195", "row(room, 239").replace("row(smoothing, 306", "row(smoothing, 290")
    text = text.replace('heading(race.done ? "MULTI PLAYER      RESULTS" : "MULTI PLAYER      DISCONNECTED");',
                        '''const bool cancelled = std::strcmp(race.message, "RACE CANCELLED") == 0;
        heading(race.done ? "MULTI PLAYER      RESULTS" :
                cancelled ? "MULTI PLAYER" : "MULTI PLAYER      DISCONNECTED");''')
    text = text.replace('options.link == adhoc ? "CHECK AD HOC AND ROOM CODE" : "CHECK WI-FI AND ROOM SETTINGS"',
                        'cancelled ? "SET UP A NEW RACE OR RETURN TO THE MENU" : "CHECK THE RELAY AND ROOM CODE"')
    return '#include "web_hints.hpp"\n' + hints.network_menu(text)


def transform(path: Path, text: str) -> str:
    if path.name == "vita_net_link.cpp":
        return Path(__file__).with_name("link.cpp").read_text(encoding="utf-8")
    if path.name == "vita_net.hpp":
        return text.replace("unsigned link=adhoc", "unsigned link=relay")
    if path.name == "vita_net_menu.cpp":
        return menu(text)
    if path.name == "vita_net.cpp":
        text = '#include "web_hints.hpp"\n' + text.replace('"HOLD START TO LEAVE"',
            'web_hints::pick("HOLD ENTER TO LEAVE","HOLD EXIT TO LEAVE","HOLD START TO LEAVE")')
        # Report one actual throttle sample per newly automated car.
        text = text.replace("unsigned pending{},replaced{};", "unsigned pending{},replaced{},bot_log{};")
        anchor = "    if(tick==1 || tick==300 || tick%600==0)"
        text = text.replace(anchor, '''\
    if(leading() && (race.bots & ~c.bot_log)) {
        for(unsigned i=0;i<race.players;++i) {
            if(human(i) || (c.bot_log & (1u<<i))) continue;
            const auto &car=s.vehicles.physics[drivers::slot(i)];
            if(car.throttle>.1f) {
                log("NET bot tick=%u player=%u throttle_pct=%d",tick,i+1,int(car.throttle*100));
                c.bot_log|=1u<<i;
            }
        }
    }
''' + anchor)
        return text
    if path.name == "source_input_session.cpp":
        anchor = "        VitaDrivingInputScope pad_context("
        return '#include <psp2/ctrl.h>\n' + text.replace(anchor, "        web_pad_scene(s);\n" + anchor)
    if path.name == "vita_menu_input.cpp":
        return text.replace("Vita stick sensitivity", "Stick sensitivity").replace("Vita-", "").replace("stick Vita", "stick")
    return hints.transform(path, text)

// Included in the relay menu unit outside of its namespace.
namespace sgn::retail {
unsigned web_relay_pointer(web_pointer::Point p)
{
    using namespace sgpplay::net;
    auto &m = sgpplay::net::menu;
    if (m.slide > .12f || m.next != Picker::none) return 0;
    auto choose = [&](unsigned choice, unsigned event = 16) -> unsigned {
        m.row = choice;
        return p.tap ? event : 0;
    };
    switch (m.screen) {
    case Screen::method:
        if (p.inside(267,171,551,215)) return choose(relay);
        if (p.inside(267,215,551,259)) return choose(split);
        break;
    case Screen::connection:
        if (m.digits[0]) {
            if (!p.tap) break;
            if (p.inside(390,218,474,260)) {
                m.cursor = unsigned((p.x - 390) / 14);
                return p.y < 239 ? 11 : 12;
            }
            if (p.inside(180,351,460,406)) return 16;
            break;
        }
        if (p.inside(66,112,579,315)) {
            const unsigned id = unsigned((p.y - 112) / 51);
            if (enabled(id)) return choose(id, p.x < 352 ? 13 : 14);
        }
        if (p.inside(170,351,470,405)) return choose(vehicle);
        break;
    case Screen::lobby:
        if (!m.matched && joined() && p.y > 348 && p.y < 396) {
            if (p.x >= (options.host ? 417 : 320)) return choose(2);
            if (!is_ready(race.local)) return choose(options.host && p.x >= 224 ? 1 : 0);
        }
        break;
    case Screen::results:
        if (p.tap && p.inside(180,353,460,408)) return 16;
        break;
    default: break;
    }
    return 0;
}
} // namespace sgn::retail

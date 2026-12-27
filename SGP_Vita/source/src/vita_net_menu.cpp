#include "vita_net_menu.hpp"
#include "vita_net.hpp"
#include "vita_net_link.hpp"
#include "vita_net_race.hpp"
#include "sgn/race_session.hpp"
#include "sgn/retail_persistence.hpp"
#include "sgn/source_main_menu_children.hpp"
#include "sgn/source_main_page.hpp"
#include "sgn/source_menu_text.hpp"
#include "sgn/source_menu_navigation.hpp"
#include "sgn/source_selection_data.hpp"
#include "sgn/source_title_page.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>

extern "C" void sgn_vita_log(const char *, ...);

namespace sgpplay::net {
namespace {
using namespace sgn::retail;
enum class Screen { method, connection, lobby, racing, results, split };
enum class Picker { none, car, track, connect };
enum Field : unsigned { role, players, room, address, port, smoothing, vehicle };
constexpr const char *methods[]{"AD HOC", "INTERNET DIRECT", "INTERNET RELAY", "SPLIT SCREEN"};
constexpr const char *difficulty[]{"EASY", "MEDIUM", "HARD"};
constexpr unsigned lap_count[]{3, 5, 9};
constexpr unsigned split = 3;

struct Menu {
    Screen screen = Screen::method;
    bool entered{}, matched{}, leaving{};
    Picker picker{}, next{};
    float slide = 1, pulse{};
    unsigned row{}, model{1}, circuit{1}, length{}, bots{}, level{};
    char digits[16]{};
    unsigned cursor{};
    const char *error{};
} menu;

void trace()
{
    constexpr const char *names[]{"method", "connection", "lobby", "racing", "results", "split"};
    sgn_vita_log("NET menu=%s row=%u link=%u host=%u room=%06u players=%u car=%u track=%u laps=%u cpu=%u\n",
        names[unsigned(menu.screen)], menu.row, options.link, unsigned(options.host), options.room, options.players,
        menu.model, menu.circuit, lap_count[menu.length], menu.bots);
}
void show(Screen next, unsigned row = 0)
{
    menu.screen = next;
    menu.row = row;
    menu.slide = 1;
    menu.pulse = 0;
    menu.leaving = false;
    menu.digits[0] = 0;
    menu.error = nullptr;
    menu.matched = false;
    trace();
}
unsigned cycle(unsigned value, int direction, unsigned count)
{
    return (value + count + direction) % count;
}
bool enabled(unsigned field)
{
    switch (field) {
    case players: case smoothing: return options.host;
    case address: return options.link == relay || (options.link == direct && !options.host);
    case port: return true; // PSP can keep a previously edited port when changing transports.
    default: return true;
    }
}
// Use the original pages, including their sorted unlock lists, category
// cursor, statistics, art, text, animation and sound. Keep a single local pad.
// Keep receiving room updates while a native selection page is active.
bool open_picker(FrontendState &f, Picker which, SourceMainMenuChildren &calls, CampaignScoreMusic &music)
{
    auto &m = menu;
    auto word = [&](unsigned a) -> unsigned & { return f.source.source_word(a); };
    const bool cars = which == Picker::car;
    const unsigned list = cars ? 0x5e38fc : 0x5e396c;
    const bool all = persistence_word(f.source.persistence.bytes, 0x74) != 0;
    unsigned count = 0;
    auto &selected = cars ? m.model : m.circuit;
    bool found = false;
    for (unsigned id = 1; id <= (cars ? 20u : 24u); ++id) {
        if (!all && !(cars ? source_car_available_437230(f, id, 6) : source_track_available_4371c0(f, id, 6)))
            continue;
        word(list + count++ * 4) = id;
        found |= selected == id;
    }
    if (!count) {
        m.error = cars ? "NO VEHICLE AVAILABLE" : "NO TRACK AVAILABLE";
        return false;
    }
    if (!found) selected = word(list);
    word(list - 4) = count;
    // Exhibition's four choices include CPU count and skill. The local
    // multiplayer variant shows just race and laps for a full human grid.
    word(0x5e3790) = !cars && options.players < 6 ? 2 : 6;
    word(0x5e379c) = 1;
    word(0x5e3798) = 0;
    word(0x5e3954) = m.model;
    word(0x5e39d4) = m.circuit;
    word(0x5e39d8) = lap_count[m.length];
    word(0x5e39dc) = m.bots;
    word(0x5e39e0) = m.level;
    if (!push_frontend_page_43dfa0(f, cars ? 33 : 34, cars ? 10 : 11, calls, calls, music)) {
        m.error = "SELECTION UNAVAILABLE";
        return false;
    }
    m.picker = which;
    sgn_vita_log("NET menu=%s car=%u track=%u available=%u\n", cars ? "vehicle" : "track",
                 m.model, m.circuit, count);
    return true;
}

void picker_returned(FrontendState &f)
{
    auto &m = menu;
    const bool car = m.picker == Picker::car;
    m.picker = Picker::none;
    const auto word = [&](unsigned a) { return f.source.source_word(a); };
    if (!word(car ? 0x5e38f4 : 0x5e3964) && joined()) {
        if (car) {
            m.model = word(0x5e3954);
            select_car(m.model);
        } else {
            m.circuit = word(0x5e39d4);
            m.length = word(0x5e39d8) == 9 ? 2 : word(0x5e39d8) == 5 ? 1 : 0;
            m.bots = std::min(word(0x5e39dc), 6 - options.players);
            m.level = word(0x5e39e0);
            select_track(m.circuit, lap_count[m.length], m.bots, m.level);
        }
    }
    f.source.source_word(0x5ff4b0) = 1;
    show(Screen::lobby, car ? 0 : 1);
}
void edit_digits(unsigned event)
{
    auto &m = menu;
    m.error = nullptr;
    if (event == 13 || event == 14) {
        do {
            m.cursor = cycle(m.cursor, event == 13 ? -1 : 1, std::strlen(m.digits));
        } while (m.digits[m.cursor] == '.');
    } else if (event == 11 || event == 12) {
        char &digit = m.digits[m.cursor];
        digit = char('0' + cycle(digit - '0', event == 11 ? 1 : -1, 10));
    } else if (event == 17) {
        m.digits[0] = 0;
    } else if (event == 16) {
        // Fixed-width decimal digits, with fixed separators in the IPv4 field.
        auto number = [&](unsigned offset, unsigned n) {
            unsigned result = 0;
            for (unsigned i = 0; i < n; ++i)
                result = 10 * result + unsigned(m.digits[offset + i] - '0');
            return result;
        };
        if (m.row == address) {
            unsigned ip[]{number(0, 3), number(4, 3), number(8, 3), number(12, 3)};
            if (!ip[0] || ip[0] >= 224 || ip[1] > 255 || ip[2] > 255 || ip[3] > 255)
                m.error = "CHECK IP ADDRESS";
            else
                std::copy_n(ip, 4, options.ip);
        } else if (m.row == room) {
            const auto code = number(0, 6);
            if (!code) m.error = "ROOM MUST BE 000001 TO 999999";
            else options.room = code;
        } else {
            const auto udp = number(0, 5);
            if (udp < 1024 || udp > 55535) m.error = "USE A PORT FROM 1024 TO 55535";
            else options.port = udp;
        }
        if (!m.error) m.digits[0] = 0;
    }
}
void configure(unsigned event)
{
    auto &m = menu;
    auto &o = options;
    if (m.digits[0]) {
        edit_digits(event);
        return;
    }
    m.error = nullptr;
    if (event == 17) {
        show(Screen::method, o.link);
        return;
    }
    const int step = event == 11 || event == 13 ? -1 : 1;
    if (event == 11 || event == 12) {
        do {
            m.row = cycle(m.row, step, vehicle + 1);
        } while (!enabled(m.row));
        return;
    }
    switch (m.row) {
    case role: o.host = !o.host; break;
    case players:
        o.players = 2 + cycle(o.players - 2, step, 5);
        m.bots = std::min(m.bots, 6 - o.players);
        break;
    case room: case port: case address:
        m.cursor = 0;
        if (m.row == address)
            std::snprintf(m.digits, sizeof m.digits, "%03u.%03u.%03u.%03u", o.ip[0], o.ip[1], o.ip[2], o.ip[3]);
        else
            std::snprintf(m.digits, sizeof m.digits, m.row == room ? "%06u" : "%05u", m.row == room ? o.room : o.port);
        break;
    case smoothing: o.smooth = 2 + cycle(o.smooth - 2, step, 11); break;
    case vehicle:
        if (event == 16) m.next = Picker::connect;
        break;
    }
}

// All dimensions are in the original 640 x 480 frontend coordinate space.
constexpr unsigned white = 0xffffffff, gold = 0xffffff80, ice = 0xff9edbff,
                   dim = 0xffb0b0c8, red = 0xffff9690, mint = 0xff94ffad;
unsigned bits(float n) { return std::bit_cast<unsigned>(n); }
const char *name(FrontendState &f, unsigned id)
{
    const auto strings = f.source.language_strings();
    const auto bytes = resolve_frontend_language_text(strings, frontend_language_text_441170(strings, id));
    return bytes.empty() ? "" : reinterpret_cast<const char *>(bytes.data());
}
const char *car_name(FrontendState &f, unsigned model) { return name(f, 0x18a + model); }
const char *track_name(FrontendState &f, unsigned circuit) { return name(f, 0x1b7 + circuit); }
struct Draw {
    FrontendState &f;
    SourceMainMenuChildren &calls;
    static void print(FrontendState &f, float x, float y, const char *line, unsigned color, float width, float scale)
    {
        if (!line || !*line) return;
        const std::span bytes(reinterpret_cast<const std::uint8_t *>(line), std::strlen(line) + 1);
        const float extent = measure_frontend_text_438910(f.world().ui.fonts.metrics(), bytes, scale);
        if (extent > width) scale *= width / extent;
        queue_frontend_text_438990(f.source, 5, 1, bits(x), bits(y), 4, bytes, bits(scale), color, 3, 0);
    }
    void label(float x, float y, const char *line, unsigned color = white, float width = 548, float scale = 1.15f)
    {
        print(f, x, y, line, color, width, scale);
    }
    void button(float x, float y, unsigned width, const char *line, bool selected,
                unsigned shape = 1, bool available = true, float size = 1, unsigned flags = 0x41)
    {
        std::uint8_t bytes[128]{};
        std::snprintf(reinterpret_cast<char *>(bytes), sizeof bytes, "%s", line);
        float scale = (shape == 4 ? 1.12f : 1.25f) * size;
        const float extent = measure_frontend_text_438910(f.world().ui.fonts.metrics(), bytes, scale);
        if (extent > width) scale *= width / extent;
        const unsigned color = !available ? dim : selected ? gold : white;
        const unsigned strip = !available ? 6 : selected ? 4 : 0;
        draw_frontend_box_borrowed_439040(f, {7, 4, bits(x), bits(y), {},
            {bits(scale), color, shape, strip, bits(size), flags, width, 0}}, bytes);
    }
    void heading(const char *text) { button(320, 50, 324, text, false, 3); }
    void footer(const char *text) { button(320, 425, 484, text, false, 4); }
    void panel(float left, float top, float right, float bottom, unsigned fill = 2)
    {
        const float dx = (right - left - 48) * menu.slide * .5f;
        const float dy = (bottom - top - 48) * menu.slide * .5f;
        const SourceMenuRect rect{bits(left + dx), bits(top + dy), bits(right - dx), bits(bottom - dy)};
        calls.frame_439450(f, 10, 111, rect, 0x40);
        calls.fill_439380(f, 13, fill, rect, 0, 0);
    }
    void preview(bool is_car, float x, float y, float scale, unsigned id)
    {
        const unsigned first = id + (is_car ? 0x109 : 0xd9);
        const unsigned second = id + (is_car ? 0x11e : 0xf1);
        calls.sprite_438710(f, 8, first, {bits(x - 255.5f * scale), bits(y), bits(scale), 0});
        calls.sprite_438710(f, 8, second, {bits(x - .5f * scale), bits(y), bits(scale), 0});
    }
    void methods_page()
    {
        calls.background_4392b0(f, 188, 0);
        const bool local = count_frontend_players_437100(f) >= 2;
        // Reuse both layers of the main menu's Multi Player emblem.
        const auto row = f.source.source_word(0x487c10) + 32;
        const auto x = bits(149 - 320 * menu.slide);
        const auto y = bits(217 - 14 * std::sin(menu.pulse));
        calls.sprite_438710(f, 12, f.source.source_word(row + 28), {x, y, bits(1), 0x203});
        calls.sprite_438710(f, 11, f.source.source_word(row + 24), {x, y, bits(1), 0x103});
        for (unsigned i = 0; i <= split; ++i)
            button(409 + (480 + 160 * i) * menu.slide, 149 + i * 44, 242, methods[i],
                   menu.row == i, 1, i != split || local);
        const char *tips[]{"PLAY NEARBY WITH PSP OR PS VITA", "CONNECT TO A HOST BY IP ADDRESS",
                           "PLAY THROUGH A RELAY SERVER", local ? "PLAY ON THIS SYSTEM" : "CONNECT A SECOND CONTROLLER"};
        label(320, 357, tips[menu.row], white, 505, 1.25f);
        footer("X   SELECT              O   BACK");
    }
    void row(unsigned field, float y, const char *key, const char *value)
    {
        const bool current = field == menu.row;
        const bool available = enabled(field);
        label(180, y, key, !available ? dim : current ? gold : white, 198, 1.2f);
        const bool edit = current && menu.digits[0];
        button(427, y, 246, edit ? "" : value, current, 2, available, .92f, 1);
        if (edit) {
            const float origin = 432 - 7 * (std::strlen(menu.digits) - 1);
            for (unsigned i = 0; menu.digits[i]; ++i) {
                char glyph[]{menu.digits[i], 0};
                const float x = origin + 14 * i;
                if (i == menu.cursor) {
                    const SourceMenuRect r{bits(x - 7), bits(y - 11), bits(x + 7), bits(y + 11)};
                    calls.fill_439380(f, 6, 0, r, 0, 0);
                }
                label(x, y, glyph, i == menu.cursor ? gold : white, 14, i == menu.cursor ? 1.3f : 1.1f);
            }
        }
    }
    void setup()
    {
        char buf[96];
        const auto &o = options;
        std::snprintf(buf, sizeof buf, "%s       %s", methods[o.link], o.host ? "HOST RACE" : "JOIN RACE");
        heading(buf);
        panel(56, 90, 584, 337);
        if (menu.slide < .12f) {
            row(role, 121, "ROLE", o.host ? "HOST" : "JOIN");
            std::snprintf(buf, sizeof buf, "%u PLAYERS", o.players);
            row(players, 158, "MAX PLAYERS", o.host ? buf : "AUTO");
            std::snprintf(buf, sizeof buf, "%06u", o.room);
            row(room, 195, "ROOM CODE", buf);
            std::snprintf(buf, sizeof buf, "%u.%u.%u.%u", o.ip[0], o.ip[1], o.ip[2], o.ip[3]);
            row(address, 232, o.link == relay ? "RELAY IP" : "HOST IP", enabled(address) ? buf : "---");
            std::snprintf(buf, sizeof buf, "%u", o.port);
            row(port, 269, o.link == adhoc ? "PDP PORT" : "UDP PORT", buf);
            std::snprintf(buf, sizeof buf, "%u TICKS   %u MS", o.smooth, (o.smooth * 1000 + 30) / 60);
            row(smoothing, 306, "SMOOTHING", o.host ? buf : "HOST SETS");
        }
        if (menu.error) label(320, 375, menu.error, red);
        else button(320, 375 + 128 * menu.slide, 251, o.host ? "CREATE ROOM" : "JOIN ROOM", menu.row == vehicle);
        footer(menu.digits[0] ? "LEFT / RIGHT  DIGIT    UP / DOWN  VALUE    X  OK    O  CANCEL"
                             : "UP / DOWN  OPTION    LEFT / RIGHT  CHANGE    X  SELECT    O  BACK");
    }
    void waiting()
    {
        const auto &r = race;
        const bool locked = menu.matched || menu.screen == Screen::racing;
        const bool local_ready = is_ready(r.local);
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s       ROOM  %06u", options.host ? "HOST" : "JOIN", options.room);
        heading(buf);
        if (!joined()) {
            panel(68, 109, 572, 355);
            if (menu.slide < .12f) {
                label(320, 151, methods[options.link], ice, 440, 1.28f);
                preview(true, 320, 182, .33f, menu.model);
                label(320, 289, busy() ? "ROOM FULL OR RACE IN PROGRESS" : status(), gold, 458, 1.2f);
                label(320, 320, busy() ? "WAITING FOR A FREE PLACE..." : "CONNECTING...");
            }
            footer("O   BACK TO ROOM SETTINGS");
            return;
        }

        unsigned count = 0, ready_count = 0;
        for (unsigned i = 0; i < r.players; ++i) {
            count += r.model[i] != 0;
            ready_count += is_ready(i);
        }
        label(320, 91, status(), white, 522, 1.09f);
        panel(36, 119, 253, 322);
        panel(275, 119, 604, 322);
        if (menu.slide < .12f) {
            preview(false, 144, 130, .485f, r.track);
            label(144, 274, track_name(f, r.track), gold, 197, 1.17f);
            std::snprintf(buf, sizeof buf, "%u LAPS    %u CPU   %s", r.laps, r.cpu, r.cpu ? difficulty[r.skill] : "");
            label(144, 299, buf, ice, 192, 1.05f);
            const float pitch = r.players > 4 ? 29 : 38;
            for (unsigned i = 0; i < r.players; ++i) {
                const bool local = i == r.local;
                const auto model = r.model[i];
                const float y = 221 + (2 * int(i) + 1 - int(r.players)) * pitch / 2;
                std::snprintf(buf, sizeof buf, "P%u", i + 1);
                label(307, y, buf, local ? gold : model ? white : dim, 35, 1.1f);
                button(409, y, 132, model ? car_name(f, model) : "OPEN", local, 1, model != 0, .81f, 1);
                const bool ready = is_ready(i);
                label(544, y, !model ? "---" : ready ? "READY" : "SETUP", !model ? dim : ready ? mint : ice, 84, 1.03f);
            }
        }
        if (locked) {
            button(320, 370, 221, menu.screen == Screen::racing ? "LOADING..." : "GET READY", true);
            footer("ALL PLAYERS READY");
            return;
        }
        const float y = 369 + 126 * menu.slide;
        const bool host = options.host;
        button(host ? 127 : 208, y, 147, "VEHICLE", menu.row == 0, 1, !local_ready, .93f);
        if (host) button(320, y, 147, "TRACK", menu.row == 1, 1, !local_ready, .93f);
        button(host ? 513 : 432, y, 147, local_ready ? "NOT READY" : "READY", menu.row == 2, 1, true, .93f);
        std::snprintf(buf, sizeof buf, "%u / %u READY       X   %s       O   LEAVE ROOM",
                      ready_count, count, local_ready ? "CANCEL READY" : "SELECT");
        footer(menu.error ? menu.error : buf);
    }
    void results()
    {
        heading(race.done ? "MULTI PLAYER      RESULTS" : "MULTI PLAYER      DISCONNECTED");
        panel(34, 91, 606, 343);
        if (menu.slide < .12f && !race.done) {
            label(320, 155, methods[options.link], ice, 490, 1.28f);
            label(320, 214, race.message[0] ? race.message : "RACE INTERRUPTED", red, 500, 1.4f);
            label(320, 275, options.link == adhoc ? "CHECK AD HOC AND ROOM CODE" : "CHECK WI-FI AND ROOM SETTINGS");
        } else if (menu.slide < .12f) {
            char buf[80];
            std::snprintf(buf, sizeof buf, "%s     %u LAPS     %u CPU", track_name(f, race.track), race.laps,
                          race.cpu + std::popcount(race.bots));
            label(320, 119, buf, gold, 500, 1.25f);
            label(79, 151, "POS", ice);
            label(238, 151, "DRIVER", ice);
            label(409, 151, "TIME", ice);
            label(532, 151, "BEST LAP", ice);
            // Keep overall positions (including CPU cars). Unclassified players come last.
            unsigned order[6]{}, best = 0;
            const unsigned count = std::min(race.players, 6u);
            const auto rank = [](unsigned i) { return race.place[i] ? race.place[i] : 7 + i; };
            for (unsigned i = 0; i < count; ++i) {
                unsigned j = i;
                while (j && rank(i) < rank(order[j - 1])) {
                    order[j] = order[j - 1];
                    --j;
                }
                order[j] = i;
                if (race.best[i] && (!best || race.best[i] < best)) best = race.best[i];
            }
            const float pitch = count > 4 ? 28 : 38;
            for (unsigned n = 0; n < count; ++n) {
                const unsigned i = order[n], color = i == race.local ? gold : white;
                const float y = 248 + (2 * int(n) + 1 - int(count)) * pitch / 2;
                std::snprintf(buf, sizeof buf, "%u", race.place[i]);
                label(79, y, race.place[i] ? buf : "DNF", color, 50);
                preview(true, 131, y - 11, .084f, race.model[i]);
                std::snprintf(buf, sizeof buf, race.bots&(1u<<i) ? "CPU%u  %s" : "P%u  %s", i + 1, car_name(f, race.model[i]));
                label(253, y, buf, color, 187);
                const auto time = [&](unsigned x, unsigned ms, unsigned tint) {
                    std::snprintf(buf, sizeof buf, "%u:%02u.%03u", ms / 60000, ms / 1000 % 60, ms % 1000);
                    label(x, y, ms ? buf : "---", tint, 106);
                };
                time(409, race.place[i] ? race.ms[i] : 0, color);
                time(532, race.best[i], best && race.best[i] == best ? mint : color);
            }
        }
        button(320, 379 + 128 * menu.slide, 226, race.done ? "RACE AGAIN" : "RACE SETUP", true);
        footer(race.done ? "X   REJOIN ROOM          O   MULTI PLAYER" : "X   RACE SETUP          O   MULTI PLAYER");
    }
    void draw()
    {
        switch (menu.screen) {
        case Screen::method: methods_page(); break;
        case Screen::connection:
            setup();
            break;
        case Screen::lobby: case Screen::racing: waiting(); break;
        case Screen::results: results(); break;
        case Screen::split: break;
        }
    }
};
} // namespace

bool picker_disconnected()
{
    return menu.picker != Picker::none && lobby() < 0;
}

unsigned opponent_limit()
{
    return menu.picker == Picker::track ? 6 - options.players : 5;
}

// Only decorate the Exhibition widget while it belongs to a network host.
// Its animations, enabled rows and focus still belong to the stock child.
void track_summary(sgn::retail::FrontendState &f, sgn::retail::SourceMenuWidgetDrawChildren &calls)
{
    if (menu.picker != Picker::track) return;
    const sgn::retail::SourceMenuRect rect{bits(424), bits(365), bits(590), bits(445)};
    calls.frame_439450(f, 10, 111, rect, 0x40);
    calls.fill_439380(f, 13, 2, rect, 0, 0);
    char info[48];
    std::snprintf(info, sizeof info, "UP TO %u PLAYERS", options.players);
    Draw::print(f, 507, 389, car_name(f, menu.model), white, 148, 1.14f);
    Draw::print(f, 507, 420, info, ice, 148, 1.05f);
}

bool track_button(sgn::retail::FrontendState &f, unsigned row, unsigned layer, unsigned style,
                  const std::array<std::uint32_t, 11> &text)
{
    if (menu.picker != Picker::track || (row != 0 && row != 3)) return false;
    std::uint8_t buf[48]{};
    char *label = reinterpret_cast<char *>(buf);
    if (!row) std::snprintf(label, sizeof buf, "SELECT TRACK");
    else {
        const auto bots = f.source.source_word(0x5e39dc);
        std::snprintf(label, sizeof buf, "%u CPU %s", bots, bots == 1 ? "Opponent" : "Opponents");
    }
    sgn::retail::SourceFrontendTextCall<8> call{layer, style, text[0], text[1], {}, {}};
    std::copy_n(text.begin() + 3, 8, call.tail.begin());
    draw_frontend_box_borrowed_439040(f, call, buf);
    return true;
}

void menu_close()
{
    if (menu.screen == Screen::lobby || (menu.screen == Screen::racing && active())) {
        cancel();
        close();
    }
    menu = {};
}

bool menu_event(sgn::retail::FrontendState &f, std::uint32_t page, std::uint32_t event,
                sgn::retail::SourceMainMenuChildren &calls, sgn::retail::CampaignScoreMusic &music)
{
    using namespace sgn::retail;
    auto &m = menu;
    if (event == 19) {
        if (!m.entered) {
            m.entered = true;
            show(Screen::method, options.link);
        } else if (m.picker != Picker::none) {
            picker_returned(f);
        } else if (m.screen == Screen::racing) {
            // Page 25 pops back to this same instance after shutdown(). Keep the
            // room and grid for another race, but consume a held accelerator or START.
            f.source.source_word(0x5ff4b0) = 1;
            show(Screen::results);
        }
        return false; // original tile, scroll, and local child activation
    }
    if (event == 20) m.leaving = true;
    if (event == 2) {
        m.slide = approach_frontend_value_43d810(m.slide, m.leaving ? 1 : 0, .018f);
        m.pulse = std::fmod(m.pulse + .047f, 6.2831853f);
        if (f.source.source_word(0x5ff3f0) == page && !m.leaving && m.screen != Screen::split) {
            const bool method = m.screen == Screen::method;
            f.source.source_word(0x5ff448) = method ? 99 : m.screen == Screen::results ? 95 : 96;
            f.source.source_word(0x5ff44c) = bits(method ? .3f : -.3f);
        }
    }
    if (event == 2 || event == 20) return false;
    if (m.screen == Screen::split) {
        if (event != 17) return false;
        calls.feedback_440890(f, event);
        show(Screen::method, split);
        return true;
    }
    if (event == 3) {
        Draw{f, calls}.draw();
        return true;
    }
    if (f.source.source_word(0x5ff3f0) != page || f.source.source_word(0x5ff3e8) != 1)
        return true;
    if (sgplink::dialog_active()) {
        // The common dialog owns the pad until all buttons have been released.
        f.source.source_word(0x5ff4b0) = 1;
        if (event != 1) return true;
    }
    if (event == 1) {
        f.source.source_word(0x5ff460) = 0;
        // Activation (19) occurs before a pop has finished. Only push a new
        // page once this parent is current and the transition has completed.
        if (m.next != Picker::none) {
            const auto next = m.next;
            m.next = Picker::none;
            if (next == Picker::connect) {
                const auto available = [&](unsigned &id, bool car) {
                    const unsigned limit = car ? 20 : 24;
                    for (unsigned i = 0; i < limit; ++i) {
                        if (persistence_word(f.source.persistence.bytes, 0x74) ||
                            (car ? source_car_available_437230(f, id, 6) : source_track_available_4371c0(f, id, 6)))
                            return true;
                        id = id % limit + 1;
                    }
                    return false;
                };
                if (!available(m.model, true) || (options.host && !available(m.circuit, false))) {
                    m.error = "NO VEHICLE OR TRACK AVAILABLE";
                    return true;
                }
                if (connect(m.model, options.host ? m.circuit : 0, lap_count[m.length], m.bots, m.level))
                    show(Screen::lobby);
                else show(Screen::results);
            } else if (!open_picker(f, next, calls, music)) {
                calls.feedback_440880(f, 9);
            }
            return true;
        }
        if (m.screen == Screen::lobby) {
            const int state = lobby();
            if (state < 0) {
                close();
                show(Screen::results);
            } else if (state == 2) {
                m.screen = Screen::racing;
                trace();
                if (!prepare_grid(f) || !push_frontend_page_43dfa0(f, 0, 25, calls, calls, music)) {
                    cancel();
                    close();
                    std::snprintf(race.message, sizeof race.message, "COULD NOT START RACE");
                    show(Screen::results);
                }
            } else if (state == 1 && !m.matched) {
                m.matched = true;
                sgn_vita_log("NET menu=matched local=%u players=%u track=%u\n", race.local, race.players, race.track);
            }
        }
        return true;
    }
    if (event < 11 || event > 17 || event == 15) return true;
    switch (m.screen) {
    case Screen::method:
        if (event == 17) return false; // pop through the original handler
        if (event == 16) {
            if (m.row == split) {
                if (count_frontend_players_437100(f) < 2) {
                    calls.feedback_440880(f, 2);
                    return true;
                }
                show(Screen::split);
            } else {
                options.link = m.row;
                show(Screen::connection, role);
            }
        } else {
            m.row = cycle(m.row, event == 11 || event == 13 ? -1 : 1, 4);
            trace();
        }
        break;
    case Screen::connection: {
        const auto previous = m.screen;
        configure(event);
        if (m.screen == previous) trace();
        if (m.error) {
            calls.feedback_440880(f, 9);
            return true;
        }
        break;
    }
    case Screen::lobby: {
        if (event == 17) {
            cancel();
            close();
            show(Screen::connection, vehicle);
            break;
        }
        if (!joined() || m.matched) return true;
        m.error = nullptr;
        if (event == 16) {
            if (m.row == 2) set_ready(!is_ready(race.local));
            else if (!is_ready(race.local))
                m.next = m.row == 0 ? Picker::car : Picker::track;
        } else if (!is_ready(race.local)) {
            const int step = event == 11 || event == 13 ? -1 : 1;
            do {
                m.row = cycle(m.row, step, 3);
            } while (!options.host && m.row == 1);
        } else return true;
        trace();
        break;
    }
    case Screen::results:
        if (event == 16) {
            show(Screen::connection, race.done ? vehicle : role);
            if (race.done) m.next = Picker::connect;
        }
        else if (event == 17) show(Screen::method, options.link);
        else return true;
        break;
    default: return true;
    }
    calls.feedback_440890(f, event);
    return true;
}
} // namespace sgpplay::net

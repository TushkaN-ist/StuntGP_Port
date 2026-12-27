"""Adapt Vita menu drawing to the most recently active browser input device."""


def section(text, start, end, replacement):
    a = text.index(start)
    b = text.index(end, a)
    return text[:a] + replacement + text[b:]


def controls_page(text):
    # Keep the Vita page, commands and navigation. The old device cards and
    # controller setup instructions describe hardware the Web build lacks.
    text = text.replace("if (player == 1) {", "if (player == 1 && web_hints::mode() == web_hints::gamepad) {")
    text = section(text, "    // 4558EE calls signed min", "\n}\n} // namespace", r'''
    const auto device = web_hints::mode();
    const auto language = source_word(f, 0x5e37b8);
    const auto lang = web_hints::column(language);
    const SourceMenuRect rect{float_bits(64), float_bits(89), float_bits(576), float_bits(383)};
    panels.frame_439450(f, 10, 111, rect, 0x40);
    panels.fill_439380(f, 13, 2, rect, 0, 0);
    const auto line = [&](int x, int y, auto value, W align, W color, float width, float scale = 1.1f) {
        const auto extent = measure_frontend_text_438910(f.world().ui.fonts.metrics(), value, scale);
        if (extent > width) scale *= width / extent;
        queue_frontend_text_438990(f.source, 5, 1, float_bits(x), float_bits(y), 4, value,
                                    float_bits(scale), color, align, 0);
    };
    line(320, 111, web_hints::bytes(web_hints::device_name(device)), 3, 0xffffff80u, 442, 1.28f);
    int y = device == web_hints::gamepad ? 137 : 143;
    for (auto action : {web_hints::navigate, web_hints::confirm, web_hints::pedals, web_hints::steer,
                        web_hints::turbo, web_hints::stunt, web_hints::camera, web_hints::recover,
                        web_hints::pause, web_hints::gear}) {
        auto &binding = web_hints::bindings[action];
        std::array<std::uint8_t, 96> buffer{};
        host_graphics_menu::Latin1Text label(buffer);
        label.append(binding.labels[lang]);
        line(95, y, label.finish(), 2, 0xff9edbffu, 199);
        line(545, y, web_hints::bytes(binding.keys[device]), 6, 0xffffffffu, 240);
        y += device == web_hints::gamepad ? 22 : 24;
    }
    if (device == web_hints::gamepad) {
        std::array<std::uint8_t, 96> buffer{};
        host_graphics_menu::Latin1Text label(buffer);
        label.append(vita_stick::sensitivity_label(language)).append(u8"  ").append(vita_stick::value_label());
        line(320, 361, label.finish(), 3, 0xffffff80u, 442);
    }''')
    return section(text, "        draw.text_438ff0(f, 2, 4,", "        draw_controls_4558e0", r'''
        {
            std::array<std::uint8_t, 96> note{};
            const auto hint = web_hints::bytes(web_hints::pick("ESC   BACK TO OPTIONS", "BACK   OPTIONS",
                                                                "LEFT / RIGHT   SENSITIVITY       B   BACK"));
            std::copy(hint.begin(), hint.end(), note.begin());
            draw_frontend_box_borrowed_439040(f, {2, 4, float_bits(320), float_bits(420), {},
                {float_bits(1.13), 0xffffffff, 4, 0, float_bits(1), 0x41, 435, 0}}, note);
        }
''')


def pause(text):
    # Sensitivity affects only the analog stick. Keyboard and touch use
    # digital directions, so leave a single selectable Back row for them.
    text = text.replace("return 2; // Controls: sensitivity and Back",
                        "return web_hints::mode() == web_hints::gamepad ? 2 : 1;")
    text = text.replace("index == 0 ? EntryKind::sensitivity",
                        "index == 0 && web_hints::mode() == web_hints::gamepad ? EntryKind::sensitivity")
    marker = "    const auto settings = host_graphics::current(); // read at every draw"
    text = text.replace(marker, r'''    if (!h.row_selected) {
        const auto device = web_hints::mode();
        const auto language = read(w.menu.requested_language);
        const auto lang = web_hints::column(language);
        float py = y + up_arrow_slot_y;
        for (auto action : {web_hints::pedals, web_hints::steer, web_hints::turbo, web_hints::stunt,
                            web_hints::camera, web_hints::recover, web_hints::pause}) {
            const auto &binding = web_hints::bindings[action];
            const char *key = binding.keys[device];
            if (device == web_hints::desktop && action == web_hints::pedals) key = "W / S";
            if (device == web_hints::desktop && action == web_hints::steer) key = "A / D";
            draw_row(w, x, width, py, binding.labels[lang], web_hints::bytes(key), 0xffbde6ffu);
            py += row_pitch;
        }
        const auto selected = [&](unsigned index) {
            return index == h.panel_row ? pulse_color(read(w.menu.highlight)) : 0xffffffffu;
        };
        if (device == web_hints::gamepad) {
            HostText buffer;
            menu::Latin1Text value(buffer);
            value.append(vita_stick::value_label());
            draw_row(w, x, width, py, vita_stick::sensitivity_label(language), value.finish(), selected(0));
            py += row_pitch;
        }
        draw_row(w, x, width, py, menu::back_label(l), {}, selected(device == web_hints::gamepad ? 1 : 0));
        return;
    }
''' + marker)
    marker = "        text(w, text_pointer(w, 98u + kind), 1, 320, 80, 0x00ffff00u, 2);"
    return text.replace(marker, marker + r'''
        const auto help = web_hints::pick("ENTER / Z   SELECT      ESC   BACK",
                                         "OK   SELECT      BACK   RETURN",
                                         "A   SELECT      B   BACK");
        text(w, web_hints::bytes(help), 1, 320, 388, 0xffffffffu, 1);''')


def player_cards(text):
    return section(text, "#if defined(__VITA__)\n        const W icon", "        if (!kind) continue;", r'''
        const auto device = id == 1 ? web_hints::mode() : web_hints::gamepad;
        constexpr const char *pads[]{"GAMEPAD 1", "GAMEPAD 2", "GAMEPAD 3", "GAMEPAD 4"};
        const auto name = !kind ? "-" : device == web_hints::desktop ? "KEYBOARD" :
                          device == web_hints::touch ? "TOUCH" : pads[id - 1];
        const auto accept = device == web_hints::desktop ? "ENTER" : device == web_hints::touch ? "OK" : "A";
        queue_frontend_text_438990(f.source, 5, 1, bits(x), bits(186), 4, web_hints::bytes(name),
                                   bits(1.f), 0xff9edbffu, 3, 0);
        if (kind)
            queue_frontend_text_438990(f.source, 5, 1, bits(x), bits(218), 4, web_hints::bytes(accept),
                                       bits(1.3f), 0xffffff80u, 3, 0);
''').replace("        player_label(f, bits(x), 140, available ? (joined ? joined_label++ : 722) : 723, color);", r'''
        if (available && !joined)
            queue_frontend_text_438990(f.source, 5, 1, bits(x), bits(143), 4, web_hints::bytes("JOIN"),
                                       bits(1.2f), color, 3, 0);
        else
            player_label(f, bits(x), 140, available ? joined_label++ : 723, color);''')


def network_menu(text):
    # Relay screen captions are drawn by the Vita frontend, outside the
    # language tables. The Vita button drawing code already fits the line.
    text = text.replace('footer("X   SELECT              O   BACK");',
        '''footer(web_hints::pick("ENTER   SELECT             ESC   BACK",
                               "OK   SELECT             BACK   RETURN",
                               "A   SELECT             B   BACK"));''')
    text = section(text, "        footer(menu.digits[0] ?", "\n    }\n    void waiting", r'''        footer(menu.digits[0] ?
            web_hints::pick("LEFT / RIGHT  DIGIT   UP / DOWN  VALUE   ENTER  OK   ESC  CANCEL",
                            "ARROWS   EDIT CODE       OK   SAVE       BACK   CANCEL",
                            "D-PAD   EDIT CODE       A   OK       B   CANCEL") :
            web_hints::pick("UP / DOWN  OPTION   LEFT / RIGHT  CHANGE   ENTER  SELECT   ESC  BACK",
                            "ARROWS   CHANGE       OK   SELECT       BACK   RETURN",
                            "D-PAD   CHANGE       A   SELECT       B   BACK"));''')
    text = text.replace('footer("O   BACK TO ROOM SETTINGS");', '''footer(web_hints::pick(
                "ESC   BACK TO ROOM SETTINGS", "BACK   ROOM SETTINGS", "B   BACK TO ROOM SETTINGS"));''')
    text = text.replace('"%u / %u READY       X   %s       O   LEAVE ROOM",',
                        '"%u / %u READY       %s   %s       %s   LEAVE ROOM",')
    text = text.replace('ready_count, count, local_ready ? "CANCEL READY" : "SELECT");',
        '''ready_count, count, web_hints::pick("ENTER","OK","A"), local_ready ? "CANCEL READY" : "SELECT",
                      web_hints::pick("ESC","BACK","B"));''')
    return section(text, '        footer(race.done ? "X', '\n    }', r'''        footer(race.done ?
            web_hints::pick("ENTER   REJOIN ROOM       ESC   MULTI PLAYER",
                            "OK   REJOIN ROOM       BACK   MULTI PLAYER",
                            "A   REJOIN ROOM       B   MULTI PLAYER") :
            web_hints::pick("ENTER   RACE SETUP       ESC   MULTI PLAYER",
                            "OK   RACE SETUP       BACK   MULTI PLAYER",
                            "A   RACE SETUP       B   MULTI PLAYER"));''')


def transform(path, text):
    name = path.name
    if name == "source_audio_enumeration_vita.cpp":
        return text.replace("PS Vita stereo output", "Browser stereo output")
    if name == "retail_frontend_language_selection.cpp":
        text = section(text, "#if defined(__VITA__)\n// Retail translations", "bool horizontal(", "")
        text = section(text, "#if defined(__VITA__)\n                vita_button_hint", "                v.catalog.text_handles", "")
        return '#include "web_menu_labels.hpp"\n' + text.replace("    v.catalog.catalog.front() = flag;",
            "    web_hints::load_labels(flag, v.catalog.text_handles, v.arena);\n    v.catalog.catalog.front() = flag;")
    if name == "source_menu_text.cpp":
        marker = "    return std::span{f.source.language_arena}.subspan(id.value - 1);"
        return '#include "web_menu_labels.hpp"\n' + text.replace(marker,
            "    if (auto line = web_hints::menu_label(f.source.language_strings(), id.value); !line.empty()) return line;\n" + marker)
    if name == "retail_frontend_language.cpp":
        marker = "    const auto sentinel = identity.value == frontend_catalog_text_tag;"
        return '#include "web_menu_labels.hpp"\n' + text.replace(marker,
            "    if (auto line = web_hints::menu_label(strings, identity.value); !line.empty()) return line;\n" + marker)
    if name == "retail_game_text.cpp":
        return section(text, "#if defined(__VITA__)\n                if (offset", "#endif", "").replace(
            "                state.offsets[definition.index] = offset;\n#endif", "                state.offsets[definition.index] = offset;")
    include = '#include "web_hints.hpp"\n'
    if name == "retail_results_submission.cpp":
        return include + text.replace("game_text(w, w.clock.phase == 2 ? 6u : 95u)",
            "w.clock.phase == 2 ? game_text(w, 6u) : web_hints::continue_prompt(w.game_text.language)")
    if name == "retail_demo_tail.cpp":
        return include + text.replace("text_bytes(w.game_text, 95)", "web_hints::continue_prompt(w.game_text.language)")
    if name == "source_control_configuration_pages.cpp":
        return include + controls_page(text)
    if name == "source_player_assignment_page.cpp":
        return include + player_cards(text)
    if name == "retail_pause_menu.cpp":
        return include + pause(text)
    return text

// Included in the Vita frontend navigation translation unit, inside
// sgn::retail. Use the same page event dispatch as a controller.
unsigned web_relay_pointer(web_pointer::Point p);
bool web_initial_pointer(FrontendState &, unsigned, web_pointer::Point);

static bool dispatch_web_pointer(FrontendState &f, unsigned page, SourceNavigationPageServices &calls)
{
    using frontend_page_words::page_word;
    const auto p = web_pointer::poll();
    if (!p || !page || web_pointer::owner != page || source_word(f, 0x5ff3e8) != 1 ||
        source_word(f, 0x5ff3f8) || source_word(f, 0x5ff4b0))
        return false;
    const unsigned callback = page_word(f, page, 16);
    auto event = [&](unsigned id) {
        source_word(f, 0x5ff460) = 0;
        const auto player = source_word(f, 0x5ff4a0);
        calls.page_event(f, page, id, player ? player : 1);
        return true;
    };
    if (callback == 0x45c080) // title
        return p.tap && event(16);
    if (callback == 0x454460) // on-screen keyboard
        return web_initial_pointer(f, page, p) && p.tap && event(16);
    if (callback == 0x4542c0) {
        const auto action = web_relay_pointer(p);
        return action && event(action);
    }

    constexpr unsigned main = 0x453210, car = 0x451aa0, track = 0x45c6a0, catalog = 0x452550;
    const bool picker = callback == car || callback == track;
    if (const auto *row = web_pointer::hit(p)) {
        // A modal exit question is drawn on top of the original main list.
        if (callback == main && row->child != page_word(f, page, page_word(f, page, 0x1c) ? 0x18 : 0x14))
            return false;
        auto current = page_word(f, row->child, 0xa4);
        const bool changed = current != row->index;
        // Go through the page, not just its widget: car category, music, help
        // text and selection side effects are all owned by the page. Stop if a
        // disabled row cannot be selected or a callback changes the page.
        for (unsigned i = 0; current != row->index && i < 32; ++i) {
            const auto prior = current;
            event(current > row->index ? 11 : 12);
            if (source_word(f, 0x5ff3f8) || source_word(f, 0x5ff3f0) != page)
                return true;
            current = page_word(f, row->child, 0xa4);
            if (current == prior || (current > row->index && prior < row->index) ||
                (current < row->index && prior > row->index)) return false;
        }
        if (p.tap && current == row->index && callback != catalog && !(callback == car && changed))
            return event(16);
        return false;
    }
    if (!p.tap) return false;
    if (picker && p.inside(38, 70, 604, 345)) {
        // Both preview windows occupy 69..389, with the description at right.
        if (p.x < 148) return event(13);
        if (p.x >= 310 && p.x < 410) return event(14);
        // A tap on the preview confirms the selected vehicle or starts a race,
        // even if the last adjusted track widget was a lap or difficulty row.
        if (callback == track) {
            const auto child = page_word(f, page, 0x14);
            for (unsigned i=0; i<32 && page_word(f, child, 0xa4); ++i) {
                const auto before = page_word(f, child, 0xa4);
                event(11);
                if (before == page_word(f, child, 0xa4)) return false;
            }
        }
        return event(16);
    }
    if (callback == catalog && p.y > 75 && p.y < 380)
        return event(p.x < 320 ? 13 : 14);
    // Continue through slides and post-race screens with a single tap.
    switch (callback) {
    case 0x455800: case 0x45bf40: case 0x45b5d0: case 0x45de00: case 0x456950: case 0x45a410:
        return event(16);
    default: return false;
    }
}

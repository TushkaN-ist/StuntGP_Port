// Included in retail_pause_menu.cpp, where the actual row table, panel and
// callback dispatcher are in scope. All commands go through the native code.
bool dispatch_pause_pointer(PauseMenuDrawWorld &w) {
    const auto p = web_pointer::poll();
    if (!p || !host_bound(w) || !read(w.physical_input.token)) return false;
    const float half = source_box_width(w) * .5f;
    if (!p.inside(320-half,169,320+half,349)) return false;
    auto &h = host(w);
    if (h.panel_open) {
        const auto count = entry_count(w);
        if (!h.row_selected) {
            // Controls shows seven static hints before the actionable rows.
            const float top = 120 + up_arrow_slot_y + 7 * row_pitch + text_half_height - row_pitch * .5f;
            if (p.y < top || p.y >= top + count * row_pitch) return false;
            h.panel_row = unsigned((p.y - top) / row_pitch);
            if (p.tap) dispatch_panel_input(w, p.x < 320 ? -1 : 1);
            return p.tap;
        }
        const auto slot = static_cast<int>(std::floor((p.y - (120+first_page_row_y+text_half_height)) / row_pitch + .5f));
        if (slot < 0 || slot >= int(page_visible_rows)) {
            if (!p.tap) return false;
            if (slot < 0 && h.first_visible)
                h.panel_row = h.first_visible - 1;
            else if (slot >= int(page_visible_rows) && h.first_visible + page_visible_rows < count)
                h.panel_row = h.first_visible + page_visible_rows;
            else return false;
            keep_selection_visible(w);
            sound(w,48);
            return true;
        }
        const auto item = h.first_visible + unsigned(slot);
        if (item >= count) return false;
        h.panel_row = item;
        if (p.tap) dispatch_panel_input(w, p.x < 320 ? -1 : 1);
        return p.tap;
    }

    for (unsigned index = 0; index <= host_row_index; ++index) {
        const auto &entry = row(w, std::min(index,camera_row));
        const float y = 120 + entry.y + text_half_height + (index == host_row_index ? row_pitch : 0);
        if (std::abs(p.y - y) > row_pitch * .5f) continue;
        if (index < controls_row && !source_row_enabled(w,index)) return false;
        h.row_selected = index == host_row_index;
        if (!h.row_selected) store(w.menu.selected_row,index);
        if (!p.tap || read(w.menu.release_count) <= 1u) return false;
        sound(w,49);
        if (index >= controls_row) open_panel(w);
        else call_callback(w,entry.callback);
        return true;
    }
    return false;
}

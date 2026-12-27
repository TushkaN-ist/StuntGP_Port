"""Integrate pointer input with the Vita page and pause dispatchers."""

def transform(path, text):
    def replace(anchor, new):
        nonlocal text
        if text.count(anchor) != 1:
            raise RuntimeError(f"Web pointer hook unavailable in {path}: {anchor!r}")
        text = text.replace(anchor, new)

    if path.name == "source_menu_page_draw.cpp":
        anchor = "    auto page = source_word(f, 0x5ff3f0);"
        replace(anchor, anchor + "\n    web_pointer::begin_page(page);")
    elif path.name == "source_menu_widget_draw.cpp":
        anchor = "            const std::array<W, 11> text{actual_x,"
        replace(anchor, """            if (style != 6 && page_word(f, child, 0xb4) && !page_word(f, child, 0x20))
                web_pointer::drawing = {child, index};
""" + anchor)
        anchor = "            y = store(double(as_float(spacing)) + double(as_float(y)));"
        replace(anchor, "            web_pointer::drawing = {};\n" + anchor)
    elif path.name == "source_menu_text.cpp":
        anchor = "    const auto y = store(double(as_float(call.y)) - double(as_float(scaled_height)) * 0.5);"
        replace(anchor, anchor + "\n    web_pointer::box(as_float(call.x), as_float(call.y), as_float(x), as_float(scaled_height));")
    elif path.name == "source_menu_navigation_binding.cpp":
        anchor = "void SourceMenuNavigationBindingChildren::dispatch_navigation_43f310(FrontendState &f)"
        replace(anchor, '#include "web_frontend_pointer.inc"\n' + anchor)
        anchor = "    dispatch_frontend_navigation_43f310(f, page, character_, *this);"
        replace(anchor, "    if (dispatch_web_pointer(f, page, *this)) return;\n" + anchor)
    elif path.name == "source_enter_name_page.cpp":
        # Grid from draw_name(320,216) and sgn_enter_name_layout. Cursor
        # movement honours the native three-character limit and OK button.
        anchor = "std::uint32_t dispatch_frontend_enter_name_page_454460("
        replace(anchor, """bool web_initial_pointer(FrontendState &f, unsigned page, web_pointer::Point p) {
    if (!p.inside(64,88,576,344)) return false;
    const unsigned x = unsigned(p.x - 64) / 64;
    const unsigned y = unsigned(p.y - 88) / 64;
    if (!admissible(f,page,x,y)) return false;
    cursor(f,page,x,y);
    return true;
}
""" + anchor)
    elif path.name == "vita_net_menu.cpp":
        text += '\n#include "web_relay_pointer.inc"\n'
    elif path.name == "retail_pause_menu.cpp":
        anchor = "void dispatch_panel_input(PauseMenuDrawWorld &w)"
        replace(anchor, "void dispatch_panel_input(PauseMenuDrawWorld &w, int pointer = 0)")
        replace("const bool left = pressed(extra.current_1a8, extra.previous_1af);",
                "const bool left = pointer < 0 || pressed(extra.current_1a8, extra.previous_1af);")
        replace("const bool right = pressed(extra.current_1a9, extra.previous_1b0);",
                "const bool right = pointer > 0 || pressed(extra.current_1a9, extra.previous_1b0);")
        replace("const bool activate = pressed(e.activate, e.activate_previous);",
                "const bool activate = (pointer && entry.kind != EntryKind::graphics) || pressed(e.activate, e.activate_previous);")
        anchor = "void reset_host_on_pause_end(PauseMenuDrawWorld &w)"
        replace(anchor, '#include "web_pause_pointer.inc"\n' + anchor)
        anchor = "    if (host_panel_open(w))\n        dispatch_panel_input(w);"
        replace(anchor, "    if (dispatch_pause_pointer(w)) {}\n    else if (host_panel_open(w))\n        dispatch_panel_input(w);")
    else:
        return text
    return '#include "web_pointer.hpp"\n' + text

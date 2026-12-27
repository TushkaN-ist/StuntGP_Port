#include "sgn/source_multiplayer_score_page.hpp"

#include "sgn/bit_reinterpret.hpp"
#include "sgn/frontend_page_words.hpp"
#include "sgn/race_session.hpp"
#include "sgn/retail_frontend_clip.hpp"
#include "sgn/source_frontend_packed_word.hpp"
#include "sgn/source_main_page.hpp"
#include "sgn/source_menu_draw_children.hpp"
#include "sgn/source_menu_fill.hpp"
#include "sgn/source_menu_text.hpp"
#include "sgn/source_script_path_formatter.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace sgn::retail
{
namespace
{
using W = std::uint32_t;
using bit_reinterpret::as_float;
using bit_reinterpret::as_signed;
using bit_reinterpret::as_word;
using frontend_page_words::page_object_bytes;
using frontend_page_words::page_pool;
using frontend_page_words::page_word;
using frontend_page_words::set_page_word;
using frontend_page_words::source_word;

constexpr W main_menu = 0x14, quit_menu = 0x18, phase = 0x1c, quit_open = 0x20, finished = 0x24;
constexpr W round_number = 0x5fd040, standings = 0x5fd010, score_text = 0x6250f8;
constexpr W mode = 0x5e3790, players = 0x5e379c, tournament_type = 0x5df640, series_length = 0x5df648;

W setting(FrontendState &f, W address)
{
    return persistence_word(f.source.persistence.bytes, address - FrontendSourceStorage::cold_base);
}

W allocate_object(FrontendState &f, W size, W name, W type, W callbacks)
{
    const W object = allocate_frontend_page_object_43d470(page_pool(f), size);
    const auto bytes = page_object_bytes(f, object, size);
    std::fill(bytes.begin(), bytes.end(), std::byte{0});
    set_page_word(f, object, 0, name);
    set_page_word(f, object, 4, type);
    set_page_word(f, object, 12, source_word(f, callbacks));
    set_page_word(f, object, 16, source_word(f, callbacks + 4));
    return object;
}

W create_text_menu(FrontendState &f, W name, W descriptor, SourceNavigationPageServices &pages)
{
    const W menu = allocate_object(f, 200, name, 41, 0x4794e8);
    if (initialize_frontend_menu_text_43c860(f, menu, descriptor, pages))
        return menu;
    release_frontend_page_object_43d4c0(page_pool(f), menu);
    return 0;
}

void show_quit_confirmation(FrontendState &f, W page, SourceMainPageServices &main, bool show)
{
    const W menu = page_word(f, page, quit_menu);
    (void)main.menu_text_event(f, menu, show ? 19 : 20, 0);
    if (show)
        (void)main.menu_text_event(f, menu, 28, 2);
    set_page_word(f, page, quit_open, show ? 1 : 0);
}

auto language(FrontendState &f, W id)
{
    const auto strings = f.source.language_strings();
    return resolve_frontend_language_text(strings, frontend_language_text_441170(strings, id));
}

void format_score(FrontendState &f, std::span<const std::uint8_t> format, std::span<const W> arguments, W return_site)
{
    const auto platform = f.shared_platform();
    SourceScriptPathCall call;
    format_save_ui_46280c(platform->state().boot_config, platform->source_application_literals(), format, arguments,
                          f.source.source_bytes(score_text, 64), return_site, call);
}

void format_round_heading(FrontendState &f)
{
    const W current = source_word(f, round_number);
    switch (source_word(f, mode))
    {
    case 7:
    {
        const W length = setting(f, series_length);
        if (length < 3)
        {
            const W limit = source_word(f, 0x4888ec + 4 * length);
            if (as_signed(current) < as_signed(limit))
                format_score(f, language(f, 680), std::array{current, limit}, 0x456d36);
            else
                format_score(f, language(f, 687), std::array{current}, 0x456d57);
            return;
        }
        if (length != 3)
            return;
        [[fallthrough]];
    }
    case 6:
        format_score(f, language(f, 681), std::array{current}, 0x456d57);
        return;
    default:
        f.source.source_bytes(score_text, 1)[0] = 0;
    }
}

void draw_label(FrontendState &f, W id, float x, float y, W color, W flags)
{
    queue_frontend_text_438990(f.source, 12, 1, as_word(x), as_word(y), 4, language(f, id), as_word(1.25f), color,
                               flags, 0);
}

void draw_formatted(FrontendState &f, float x, float y, W color, W flags, W digit_spacing = 0)
{
    if (digit_spacing)
        f.world().ui.fonts.metrics().digit_advance_bits = digit_spacing;
    queue_frontend_text_438990(f.source, 12, 0, as_word(x), as_word(y), 4, f.source.source_bytes(score_text, 64),
                               as_word(1.25f), color, flags, digit_spacing);
}

void draw_standings_456c80(FrontendState &f, W page)
{
    const SourceMenuRect rect{as_word(160.0f), as_word(120.0f), as_word(480.0f), as_word(280.0f)};
    draw_frontend_frame_439450(f, 10, 110, rect, 0x40);
    draw_frontend_fill_439380(f, 13, 2, rect, 0, 0);
    format_round_heading(f);
    draw_formatted(f, 320, 140, 0xffffffff, 3);

    const W type = setting(f, tournament_type);
    constexpr W heading_color = 0xffff8080, row_color = 0xffc8c8ff;
    draw_label(f, 682, 259, 160, heading_color, 6);
    draw_label(f, source_word(f, mode) == 7 && type < 3 ? 683 + type : 683, 350, 160, heading_color, 6);
    draw_label(f, 174, 405, 160, heading_color, 3);

    float y = 180.0f;
    for (int row = 0; row < as_signed(source_word(f, players)); ++row, y += 20.0f)
    {
        const W entry = standings + static_cast<W>(row) * 12;
        format_score(f, language(f, 31), std::array{source_word(f, entry) + 1}, 0x456e66);
        draw_formatted(f, 243, y, row_color, 6);
        format_score(f, f.source.source_bytes(0x488918, 4), std::array{source_word(f, entry + 4)}, 0x456ea3);
        draw_formatted(f, 350, y, row_color, 6, as_word(14.0f));
        format_score(f, f.source.source_bytes(0x48891c, 4), std::array{source_word(f, entry + 8)}, 0x456ee3);
        draw_formatted(f, 405, y, row_color, 6, as_word(14.0f));
    }
    if (page_word(f, page, finished))
        draw_label(f, 688 + source_word(f, standings), 320, y, 0xffffffff, 3);
}

void draw_player_icon_456bf0(FrontendState &f, W page, SourceTitlePageServices &draw)
{
    if (as_signed(source_word(f, players)) <= 1)
        return;
    const double angle = double(as_float(page_word(f, page, phase))) * double(3.1415927f);
    const W x = as_word(static_cast<float>(as_float(source_word(f, 0x4888cc)) - (std::sin(angle) * 20.0 + 110.0)));
    const W y = source_word(f, 0x4888d0);
    const W player = source_word(f, 0x5e3798);
    draw.sprite_438710(f, 13, 53 + player, {x, y, as_word(1.0f), 0x203});
    draw.sprite_438710(f, 12, 49 + player, {x, y, as_word(1.0f), 0x103});
}
} // namespace

W create_frontend_multiplayer_score_page_43e000(FrontendState &f, W key, SourceNavigationPageServices &pages,
                                                SourceMainPageServices &main)
{
    f.shared_platform()->require_owner_thread();
    const W page = allocate_object(f, 40, 0x4798ac, 38, 0x4888f8);
    const W length = setting(f, series_length);
    const bool final_round = source_word(f, mode) == 7 && length < 3 &&
                             as_signed(source_word(f, round_number)) >= as_signed(source_word(f, 0x4888ec + length * 4));
    source_word(f, 0x4888e8) = final_round ? 0x488880 : 0x488820;
    set_page_word(f, page, finished, final_round ? 1 : 0);

    const W choices = create_text_menu(f, 0x488900, 0x4888c0, pages);
    set_page_word(f, page, main_menu, choices);
    (void)main.menu_text_event(f, choices, 24, 0);
    (void)main.menu_text_event(f, choices, 22, 0);
    const W confirm = create_text_menu(f, 0x48890c, 0x4887f0, pages);
    set_page_word(f, page, quit_menu, confirm);
    (void)main.menu_text_event(f, confirm, 24, 0);
    source_word(f, 0x5fcfec) = 0;
    set_page_word(f, page, 8, key);
    return page;
}

void destroy_frontend_multiplayer_score_page_456910(FrontendState &f, W page)
{
    f.shared_platform()->require_owner_thread();
    for (W offset : {main_menu, quit_menu})
    {
        const W child = page_word(f, page, offset);
        if (page_word(f, child, 12) != 0x43c970)
            throw FormatError("PageQuickScore reached an unknown MenuText destructor");
        release_frontend_page_object_43d4c0(page_pool(f), child);
        set_page_word(f, page, offset, 0);
    }
}

W dispatch_frontend_multiplayer_score_page_456950(FrontendState &f, W page, W event, SourceNavigationPageServices &pages,
                                                  CampaignScoreMusic &music, SourceMainPageServices &main,
                                                  SourceTitlePageServices &draw)
{
    f.shared_platform()->require_owner_thread();
    switch (event)
    {
    case 2:
    {
        (void)main.menu_text_event(f, page_word(f, page, main_menu), event, 0);
        (void)main.menu_text_event(f, page_word(f, page, quit_menu), event, 0);
        const double next = double(as_float(page_word(f, page, phase))) + double(0.03f);
        set_page_word(f, page, phase, as_word(static_cast<float>(next - std::trunc(next))));
        break;
    }
    case 3:
        draw_standings_456c80(f, page);
        draw_player_icon_456bf0(f, page, draw);
        set_frontend_clip_438190(f.source, {0, 0, as_word(640.0f), as_word(480.0f)});
        (void)main.menu_text_event(f, page_word(f, page, main_menu), event, 0);
        (void)main.menu_text_event(f, page_word(f, page, quit_menu), event, 0);
        if (source_word(f, mode) == 6)
            main.background_4392b0(f, 652, 0);
        else if (source_word(f, mode) == 7)
        {
            const W type = setting(f, tournament_type);
            if (type < 3)
                main.background_4392b0(f, 677 + type, 0);
        }
        break;
    case 11:
    case 12:
    case 16:
    {
        const bool confirm = page_word(f, page, quit_open) != 0;
        const W child = page_word(f, page, confirm ? quit_menu : main_menu);
        (void)main.menu_text_event(f, child, event, 0);
        if (event != 16)
            break;
        const W choice = main.menu_text_event(f, child, 26, 0);
        if (choice == 1)
            show_quit_confirmation(f, page, main, !confirm);
        else if (confirm || choice == 0)
        {
            source_word(f, 0x5fcfec) = confirm || page_word(f, page, finished) ? 2 : 1;
            (void)pop_frontend_page_43eef0(f, pages, music);
        }
        break;
    }
    case 17:
        if (page_word(f, page, finished))
            pages.feedback_440880(f, 9);
        else
        {
            main.feedback_440890(f, event);
            show_quit_confirmation(f, page, main, !page_word(f, page, quit_open));
        }
        break;
    case 19:
        source_word(f, 0x5ff46c) = 1;
        set_frontend_packed_word_43dd10(f.source, 0x114311);
        source_word(f, 0x5ff448) = 95;
        source_word(f, 0x5ff44c) = as_word(0.3f);
        source_word(f, 0x5ff450) = as_word(-0.5f);
        [[fallthrough]];
    case 20:
        (void)main.menu_text_event(f, page_word(f, page, main_menu), event, 0);
        break;
    }
    return 0;
}
} // namespace sgn::retail

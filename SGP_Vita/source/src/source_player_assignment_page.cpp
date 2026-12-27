#include "sgn/source_player_assignment_page.hpp"
#include "sgn/frontend_page_words.hpp"
#include "sgn/race_session.hpp"
#include "sgn/source_frontend_packed_word.hpp"
#include "sgn/source_main_page.hpp"
#include "sgn/source_menu_draw_children.hpp"
#include "sgn/source_menu_fill.hpp"
#include "sgn/source_menu_text.hpp"
#include <algorithm>
#include <bit>
#include <charconv>

namespace sgn::retail
{
namespace
{
using W = std::uint32_t;
using namespace frontend_page_words;
constexpr W countdown_start = 659;

W bits(float v) { return std::bit_cast<W>(v); }

W controller_kind(FrontendState &f, W id)
{
    const auto &world = f.world();
    const auto kind = world.source_input.physical[id - 1].activity_kind;
    return world.menu_input.raw_words[id - 1].word_0 && kind - 1u < 5u ? kind : 0;
}

void refresh_devices(FrontendState &f, W page)
{
    for (W id = 1; id <= 4; ++id)
    {
        const W available = controller_kind(f, id) != 0;
        set_page_word(f, page, 0x20 + 4 * id, available);
        set_page_word(f, page, 0x34 + 4 * id, available);
    }
}

bool pressed(FrontendState &f, W id, W button)
{
    const auto address = 0x5da2e8 + 24 * id + button;
    return f.source.source_bytes(address, 1)[0] && !f.source.source_bytes(address + 8, 1)[0];
}

bool input_locked(FrontendState &f)
{
    source_word(f, 0x5ff460) = 0;
    return source_word(f, 0x5ff464) != 0;
}

W joined_count(FrontendState &f, W page)
{
    W count = 0;
    for (W id = 1; id <= 4; ++id)
        count += page_word(f, page, 0x48 + 4 * id) != 0;
    return count;
}

void assign_players(FrontendState &f, W page, SourceNavigationPageServices &pages, CampaignScoreMusic &music)
{
    refresh_devices(f, page);
    auto countdown = page_word(f, page, 0x1c);
    for (W id = 1; id <= 4; ++id)
    {
        const auto offset = 0x48 + 4 * id;
        const bool joined = page_word(f, page, offset) != 0;
        if (!controller_kind(f, id))
        {
            if (!joined) continue;
        }
        else if (pressed(f, id, 5) || pressed(f, id, 6))
        {
            if (input_locked(f)) continue;
        }
        else
        {
            if (joined && (pressed(f, id, 3) || pressed(f, id, 4) || pressed(f, id, 1) || pressed(f, id, 2)) &&
                !input_locked(f) && joined_count(f, page) >= 2)
            {
                countdown -= countdown % 60;
                pages.feedback_440880(f, 3);
            }
            continue;
        }
        pages.feedback_440880(f, joined ? 2 : 3);
        set_page_word(f, page, offset, !joined);
        refresh_devices(f, page);
    }
    if (joined_count(f, page) < 2)
        countdown = countdown_start;
    else if (countdown)
    {
        const auto seconds = countdown / 60;
        if (--countdown / 60 != seconds)
            pages.feedback_440880(f, 10);
    }
    set_page_word(f, page, 0x1c, countdown);
    if (countdown) return;
    W count = 0;
    for (W id = 1; id <= 4; ++id)
        if (page_word(f, page, 0x48 + 4 * id))
            source_word(f, 0x5e3c0c + 4 * count++) = id;
    source_word(f, 0x5e379c) = count;
    if (count >= 2)
    {
        pages.feedback_440880(f, 3);
        (void)pop_frontend_page_43eef0(f, pages, music);
    }
}

void panel(FrontendState &f, W layer, W border, W fill, SourceMenuRect rect)
{
    draw_frontend_frame_439450(f, layer, border, rect, 64);
    draw_frontend_fill_439380(f, layer + 3, fill, rect, 0, 0);
}

void player_label(FrontendState &f, W x, float y, W id, W color)
{
    const auto strings = f.source.language_strings();
    const auto text = resolve_frontend_language_text(strings, frontend_language_text_441170(strings, id));
    queue_frontend_text_438990(f.source, 12, 1, x, bits(y), 4, text, bits(1.25f), color, 3, 0);
}

void draw_players(FrontendState &f, W page, SourceNavigationPageServices &pages,
                  SourceMainPageServices &main, SourceTitlePageServices &draw)
{
    main.background_4392b0(f, 193, 0);
    draw.text_438ff0(f, 2, 4, {bits(320), bits(420), 208, bits(1.25f), 0xffffffff, 4, 0, bits(1), 0x41, 0xfffffe70, 0});
    const bool missing = count_frontend_players_437100(f) < 2;
    if (missing != bool(page_word(f, page, 0x18)))
    {
        pages.feedback_440880(f, missing ? 7 : 8);
        set_page_word(f, page, 0x18, missing);
    }
    const bool blink = (source_word(f, 0x5ff45c) & 0x20) != 0;
    if (missing)
    {
        panel(f, 3, 112 - blink, 2, {bits(120), bits(310), bits(520), bits(370)});
        draw.text_438ba0(f, 5, 4, {bits(320), bits(340), 206, bits(1.5f), 0xffffffff, 0x803});
    }
    W joined_label = 724;
    for (W id = 1; id <= 4; ++id)
    {
        const float x = 95.f + 150.f * static_cast<float>(id - 1);
        panel(f, 10, 111, 0, {bits(x - 64), bits(126), bits(x + 64), bits(274)});
        const auto kind = controller_kind(f, id);
#if defined(__VITA__)
        const W icon = kind ? 369 : 368; // Vita buttons and paired pads both use the stock gamepad sprite.
#else
        const W icon = kind ? 369 + 3 * (kind - 1) : 368;
#endif
        draw.sprite_438710(f, 12, icon, {bits(x), bits(200), bits(.8f), 3});
        if (!kind) continue;
        const bool available = page_word(f, page, 0x34 + 4 * id) != 0;
        const bool joined = page_word(f, page, 0x48 + 4 * id) != 0;
        const W color = available && (joined || blink) ? 0xffffffff : 0xffc8c8ff;
        player_label(f, bits(x), 140, available ? (joined ? joined_label++ : 722) : 723, color);
        const auto feedback = f.world().source_input.physical[id - 1].feedback_mode;
        if (feedback == 1 || feedback == 2)
            player_label(f, bits(x), 260, 711 + feedback, color);
    }
    if (missing) return;
    const auto countdown = page_word(f, page, 0x1c);
    auto text = f.source.source_bytes(0x6250b8, 64);
    auto *first = reinterpret_cast<char *>(text.data());
    auto end = std::to_chars(first, first + text.size() - 1, countdown / 60);
    *end.ptr = 0;
    panel(f, 10, 111, 2, {bits(288), bits(320), bits(352), bits(360)});
    queue_frontend_text_438990(f.source, 12, 0, bits(320), bits(340), 2, text, bits(2),
                               countdown < 240 ? 0xffff8080 : 0xffffffff, 3, 0);
}
}

W create_player_assignment_page(FrontendState &f, W key)
{
    f.shared_platform()->require_owner_thread();
    const auto page = allocate_frontend_page_object_43d470(page_pool(f), 0x5c);
    const auto bytes = frontend_page_object_bytes(page_pool(f), page, 0x5c);
    std::fill(bytes.begin(), bytes.end(), std::byte{});
    set_page_word(f, page, 0, 0x479870);
    set_page_word(f, page, 4, 28);
    set_page_word(f, page, 12, source_word(f, 0x488760));
    set_page_word(f, page, 16, source_word(f, 0x488764));
    set_page_word(f, page, 20, 15);
    set_page_word(f, page, 28, countdown_start);
    source_word(f, 0x5e379c) = 0;
    for (W i = 0; i < 5; ++i)
        source_word(f, 0x5e3c08 + 4 * i) = 0;
    refresh_devices(f, page);
    set_page_word(f, page, 8, key);
    return page;
}

void dispatch_player_assignment_page(FrontendState &f, W page, W event, SourceNavigationPageServices &pages,
                                     CampaignScoreMusic &music, SourceMainPageServices &main, SourceTitlePageServices &draw)
{
    f.shared_platform()->require_owner_thread();
    switch (event)
    {
    case 1:
        if (auto warmup = page_word(f, page, 0x14))
            set_page_word(f, page, 0x14, warmup - 1);
        else
            assign_players(f, page, pages, music);
        break;
    case 3:
        draw_players(f, page, pages, main, draw);
        break;
    case 17:
        pages.feedback_440880(f, 2);
        source_word(f, 0x5e3c08) = 1;
        (void)pop_frontend_page_43eef0(f, pages, music);
        break;
    case 19:
        source_word(f, 0x5ff46c) = 1;
        set_frontend_packed_word_43dd10(f.source, 0x114311);
        source_word(f, 0x5ff448) = 99;
        source_word(f, 0x5ff44c) = bits(.3f);
        source_word(f, 0x5ff450) = bits(-.5f);
        break;
    }
}
}

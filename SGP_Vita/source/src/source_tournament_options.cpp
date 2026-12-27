#include "sgn/source_tournament_options.hpp"
#include "sgn/source_main_page.hpp"
#include "sgn/source_title_page.hpp"
#include "sgn/source_frontend_packed_word.hpp"
#include "sgn/frontend_page_words.hpp"
#include "sgn/bit_reinterpret.hpp"
#include "sgn/race_session.hpp"
#include <algorithm>
#include <array>

namespace sgn::retail
{
namespace
{
using W = std::uint32_t;
using namespace frontend_page_words;
constexpr std::array<int, 6> choices{2, 2, 3, 3, 4, 4};
constexpr std::array<W, 6> first_label{659, 661, 663, 666, 669, 673};
constexpr W settings_offset = 0x5df634 - 0x5df560;

void save_options_455fc0(FrontendState &f, W page)
{
    for (W i = 0; i < choices.size(); ++i)
        persistence_word(f.source.persistence.bytes, settings_offset + 4u * i, page_word(f, page, 24u + 4u * i));
}
void update_labels_455f60(FrontendState &f, W page)
{
    const W rows = source_word(f, 0x488740);
    for (W i = 0; i < choices.size(); ++i)
        source_word(f, rows + 44u + 32u * i) = first_label[i] + page_word(f, page, 24u + i * 4u);
}
} // namespace

W create_frontend_tournament_options(FrontendState &f, W key, SourceNavigationPageServices &pages,
                                     SourceMainPageServices &main)
{
    f.shared_platform()->require_owner_thread();
    const auto page = allocate_frontend_page_object_43d470(page_pool(f), 48);
    const auto parent = page_object_bytes(f, page, 48);
    std::fill(parent.begin(), parent.end(), std::byte{});
    set_page_word(f, page, 12, source_word(f, 0x488748));
    set_page_word(f, page, 16, source_word(f, 0x48874c));
    set_page_word(f, page, 4, 18);
    set_page_word(f, page, 0, 0x4797cc);

    const W child = allocate_frontend_page_object_43d470(page_pool(f), 200);
    const auto object = page_object_bytes(f, child, 200);
    std::fill(object.begin(), object.end(), std::byte{});
    set_page_word(f, child, 12, source_word(f, 0x4794e8));
    set_page_word(f, child, 16, source_word(f, 0x4794ec));
    set_page_word(f, child, 4, 41);
    set_page_word(f, child, 0, 0x488750);
    if (initialize_frontend_menu_text_43c860(f, child, 0x488718, pages))
        set_page_word(f, page, 20, child);
    else
        release_frontend_page_object_43d4c0(page_pool(f), child);
    const W text = page_word(f, page, 20);
    (void)main.menu_text_event(f, text, 24, 0);
    (void)main.menu_text_event(f, text, 22, 0);
    for (W i = 0; i < choices.size(); ++i)
    {
        const auto setting = persistence_word(f.source.persistence.bytes, settings_offset + i * 4u);
        set_page_word(f, page, 24u + i * 4u, static_cast<W>(bit_reinterpret::as_signed(setting) % choices[i]));
    }
    source_word(f, 0x5fd044) = 0;
    set_page_word(f, page, 8, key);
    return page;
}

void destroy_frontend_tournament_options(FrontendState &f, W page)
{
    f.shared_platform()->require_owner_thread();
    const auto text = page_word(f, page, 20);
    if (page_word(f, text, 12) != 0x43c970)
        throw FormatError("455D70 child has an unexpected MenuText destructor");
    release_frontend_page_object_43d4c0(page_pool(f), text);
    set_page_word(f, page, 20, 0);
}

W dispatch_frontend_tournament_options(FrontendState &f, W page, W event, SourceNavigationPageServices &pages,
                                       CampaignScoreMusic &music, SourceMainPageServices &main,
                                       SourceTitlePageServices &draw)
{
    f.shared_platform()->require_owner_thread();
    switch (event)
    {
    case 19:
        source_word(f, 0x5ff46c) = 1;
        set_frontend_packed_word_43dd10(f.source, 0x114311);
        source_word(f, 0x5ff448) = 99;
        source_word(f, 0x5ff44c) = 0x3e99999a;
        source_word(f, 0x5ff450) = 0xbf000000;
        (void)main.menu_text_event(f, page_word(f, page, 20), event, 0);
        break;
    case 3:
        update_labels_455f60(f, page);
        main.background_4392b0(f, 658, 0);
        draw.text_438ff0(f, 2, 4, {0x43a00000, 0x43d20000, 711, 0x3fa00000, 0xffffffff,
                                  4, 0, 0x3f800000, 0x41, 0xfffffe70, 0});
        [[fallthrough]];
    case 2:
    case 11:
    case 12:
    case 20:
        (void)main.menu_text_event(f, page_word(f, page, 20), event, 0);
        break;
    case 16: {
        const auto text = page_word(f, page, 20);
        (void)main.menu_text_event(f, text, event, 0);
        const W row = main.menu_text_event(f, text, 26, 0);
        if (row == 0)
        {
            save_options_455fc0(f, page);
            (void)pop_frontend_page_43eef0(f, pages, music);
        }
        else if (row <= choices.size())
        {
            const W offset = 24u + (row - 1u) * 4u;
            const auto incremented = bit_reinterpret::as_signed(page_word(f, page, offset) + 1u);
            set_page_word(f, page, offset, static_cast<W>(incremented % choices[row - 1u]));
        }
        break;
    }
    case 17:
        if (pop_frontend_page_43eef0(f, pages, music))
            main.feedback_440890(f, event);
        source_word(f, 0x5fd044) = 1;
        save_options_455fc0(f, page);
        break;
    }
    return 0;
}
} // namespace sgn::retail

#include "sgn/source_multiplayer_exhibition.hpp"
#include "sgn/source_multiplayer_tournament.hpp"
#include "sgn/source_start_mode2.hpp"
#include "source_multiplayer_race.hpp"
#include "sgn/bit_reinterpret.hpp"
#include <array>
#include <cstring>

namespace sgn::retail
{
namespace
{
using W = std::uint32_t;
using sgn::bit_reinterpret::as_signed;
constexpr W roster = 0x61c008;
constexpr W result = 0x61c048;
using multiplayer::scores;
using multiplayer::round_number;
using multiplayer::selected_cars;
using multiplayer::controllers;

W random_index(VehicleRandom &random, W count)
{
    const W draw = multiplayer::next_random(random);
    if (!count)
        throw FormatError("multiplayer selection has no available entries");
    return (draw & 255u) % count;
}

void prepare_race_43aa50(FrontendState &f, SourceMode2RouteServices &calls)
{
    auto word = [&](W at) { return f.source.source_word(at); };
    f.source.race_return_selector = 6;
    auto &buffers = f.source.race_return_bindings[6];
    buffers.roster = f.source.source_bytes(roster, 0x3c);
    const W count = word(roster + 0x30);
    buffers.result = f.source.source_bytes(result, 0x58);
    auto view = multiplayer::prepare_split_race(f, word(roster + 0x34), word(roster + 0x38), count);
    if (count - 1u >= multiplayer::max_players)
        return; // 43AB11 skips the roster and returns for other counts
    for (W row = 0; row < count; ++row)
    {
        const W entry = roster + row * 12u;
        const W grid = word(entry + 8u) - 1u;
        if (grid >= view.selection.size())
            throw FormatError("43AA50 grid outside its six vehicle slots");
        const W player = row + 1u;
        bind_frontend_race_input(view.state, word(entry), grid, player);
        auto &selected = view.selection[grid];
        const auto format = frontend_language_text_441170(f.source.language_strings(), 31);
        std::array<std::uint8_t, 64> name;
        const W length = calls.format_name_46280c(f, format, player, name);
        if (!length || length > selected.name.size() || name[length - 1u] != 0)
            throw FormatError("43AB92 player name outside its selection record");
        std::memcpy(selected.name.data(), name.data(), length);
        selected.kind = 2;
        selected.control = 0;
        multiplayer::select_view(view, row, grid);
        prepare_frontend_stock_configuration_43a430(f, selected, word(entry + 4u), 8);
    }
}
} // namespace

void random_multiplayer_cars_44d420(FrontendState &f, SourceMode2RouteServices &calls)
{
    std::array<W, 20> available;
    W count = 0;
    for (W car = 1; car <= 20; ++car)
        if (calls.car_available_437230(f, car, f.source.source_word(0x5e3790)) ||
            persistence_word(f.source.persistence.bytes, 0x74))
            available[count++] = car;
    for (W player = 0; player < multiplayer::players(f); ++player)
        f.source.source_word(selected_cars + player * 4u) = available[random_index(f.world().random, count)];
}

void random_multiplayer_track_44d4a0(FrontendState &f)
{
    const W index = random_index(f.world().random, f.source.source_word(0x5e3968));
    f.source.source_word(0x5e39d4) = f.source.source_word(0x5e396cu + index * 4u);
}

void advance_multiplayer_exhibition_44d100(FrontendState &f, SourcePageFactoryServices &factory,
                                           SourceNavigationPageServices &pages, CampaignScoreMusic &music,
                                           SourceMode2RouteServices &calls)
{
    f.shared_platform()->require_owner_thread();
    auto word = [&](W address) -> W & { return f.source.source_word(address); };
    auto push = [&](W key, W page) { (void)push_frontend_page_43dfa0(f, key, page, factory, pages, music); };
    auto &phase = word(0x5e3794);
    switch (phase)
    {
    case 0:
        multiplayer::reset_series(f);
        phase = 1;
        return;
    case 1:
        word(0x5ff4a0) = word(0x5e37a4);
        push(24, 24);
        phase = 2;
        return;
    case 2:
        if (word(0x5e3c08))
        {
            phase = 7;
            return;
        }
        multiplayer::choose_initial_track(f, calls);
        word(0x5ff4a0) = word(controllers + word(multiplayer::player_cursor) * 4u);
        push(26, 11);
        phase = 3;
        return;
    case 3: {
        random_multiplayer_cars_44d420(f, calls); // precedes even the cancel branch
        if (word(0x5e3964))
        {
            phase = as_signed(word(round_number)) > 0 ? 5u : 1u;
            return;
        }
        ++word(round_number);
        const W count = multiplayer::players(f);
        word(roster + 0x30) = count;
        for (W i = 0; i < count; ++i)
        {
            word(roster + i * 12u) = word(controllers + i * 4u);
            word(roster + i * 12u + 4u) = word(selected_cars + i * 4u);
            word(roster + i * 12u + 8u) = word(scores + i * 8u + 4u);
        }
        word(roster + 0x34) = word(0x5e39d4);
        word(roster + 0x38) = word(0x5e39d8);
        prepare_race_43aa50(f, calls);
        phase = 4;
        push(0, 25);
        return;
    }
    case 4:
        if (word(result))
        {
            phase = 7;
            return;
        }
        for (W i = 0; as_signed(i) < as_signed(word(result + 0x54)); ++i)
        {
            const W place = word(result + 4u + i * 20u);
            // 43DC20 returns participant count + 1 - placing for the next grid.
            word(scores + i * 8u + 4u) = word(result + 0x54) + 1u - place;
            word(scores + i * 8u) += word(0x5fcfb4u + place * 8u);
        }
        build_multiplayer_standings_44d030(f);
        phase = 5;
        return;
    case 5:
        push(27, 33);
        phase = 6;
        return;
    case 6:
        if (word(0x5fcfec) == 1)
        {
            phase = 2;
            random_multiplayer_track_44d4a0(f);
        }
        else if (word(0x5fcfec) == 2)
            phase = 7;
        return;
    case 7:
        word(0x5ff4a0) = word(0x5e37a4);
        calls.finish_race_43d500(f, 0);
        phase = 8;
        return;
    case 8:
        (void)pop_frontend_page_43eef0(f, pages, music);
        return;
    }
}
} // namespace sgn::retail

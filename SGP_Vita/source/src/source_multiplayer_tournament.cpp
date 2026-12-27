#include "sgn/source_multiplayer_tournament.hpp"
#include "source_multiplayer_race.hpp"
#include "sgn/frontend_page_words.hpp"
#include "sgn/source_start_mode2.hpp"
#include <algorithm>
#include <array>
#include <bit>

namespace sgn::retail
{
namespace
{
using Word = std::uint32_t;
using frontend_page_words::source_word;
constexpr Word tournament_roster = 0x61c208, tournament_result = 0x61c2d8;
using multiplayer::controllers;
using multiplayer::player_count;
using multiplayer::player_cursor;
using multiplayer::players;
using multiplayer::round_number;
using multiplayer::scores;
using multiplayer::selected_cars;
using multiplayer::standings;

Word setting(FrontendState &f, Word address)
{
    return persistence_word(f.source.persistence.bytes, address - FrontendSourceStorage::cold_base);
}

Word choose_free_grid(FrontendState &f, Word count)
{
    std::array<bool, 7> occupied{};
    for (Word i = 0; i < count; ++i)
    {
        const Word grid = source_word(f, tournament_roster + i * 32 + 4);
        if (grid > 0 && grid < occupied.size())
            occupied[grid] = true;
    }
    for (Word i = 1; i < occupied.size(); ++i)
        if (!occupied[i])
            return i;
    return 0;
}

void fill_ai_slots_44e350(FrontendState &f)
{
    const Word difficulty = setting(f, 0x5df644) - 1u;
    if (std::bit_cast<std::int32_t>(difficulty) < 0)
        return;
    auto &count = source_word(f, 0x61c2c8);
    while (count < 6)
    {
        const Word profile = ((multiplayer::next_random(f.world().random) >> 8) & 3u) + difficulty * 4;
        const Word src = 0x5fcde8 + profile * 24;
        const Word dst = tournament_roster + count * 32;
        source_word(f, dst) = 0;
        source_word(f, dst + 4) = choose_free_grid(f, count);
        const auto name = f.source.source_bytes(src, 8);
        const auto end = std::find(name.begin(), name.end(), 0);
        if (end == name.end())
            throw FormatError("tournament AI CSV name has no terminator in its field");
        std::copy(name.begin(), end + 1, f.source.source_bytes(dst + 8, name.size()).begin());
        for (Word offset = 8; offset < 24; offset += 4)
            source_word(f, dst + 8 + offset) = source_word(f, src + offset);
        ++count;
    }
}

void prepare_tournament_race_43ac00(FrontendState &f)
{
    auto &src = f.source;
    src.race_return_selector = 7;
    src.race_return_bindings[7] = {src.source_bytes(tournament_roster, 0xd0), src.source_bytes(tournament_result, 0x80)};
    const Word count = source_word(f, 0x61c2c8);
    const Word humans = source_word(f, 0x61c2cc);
    auto launch = multiplayer::prepare_split_race(f, source_word(f, 0x61c2d0), source_word(f, 0x61c2d4), humans);
    if (humans < 1 || humans > multiplayer::max_players)
        return;
    if (count > 6)
        throw FormatError("tournament roster exceeds the six starting grid slots");
    for (Word i = 0; i < count; ++i)
    {
        const Word row = tournament_roster + i * 32;
        const Word grid = source_word(f, row + 4) - 1;
        if (grid >= launch.selection.size())
            throw FormatError("tournament roster grid outside selection owners");
        auto &car = launch.selection[grid];
        car.kind = 2;
        const auto name = src.source_bytes(row + 8, car.name.size());
        const auto end = std::find(name.begin(), name.end(), 0);
        if (end == name.end())
            throw FormatError("tournament driver name exceeds the selection owner");
        std::copy(name.begin(), end + 1, car.name.begin());
        const Word controller = source_word(f, row);
        Word livery = 0;
        if (controller)
        {
            car.control = 0;
            bind_frontend_race_input(launch.state, controller, grid, i + 1);
            multiplayer::select_view(launch, i, grid);
        }
        else
        {
            car.control = 1;
            car.ai_skill = source_word(f, row + 28);
            car.ai_mode = source_word(f, row + 24);
            livery = source_word(f, row + 20);
        }
        prepare_frontend_stock_configuration_43a430(f, car, source_word(f, row + 16), livery);
    }
}

void start_round(FrontendState &f, SourceMode2RouteServices &calls)
{
    auto count = players(f);
    ++source_word(f, round_number);
    source_word(f, 0x61c2cc) = source_word(f, 0x61c2c8) = count;
    for (Word i = 0; i < count; ++i)
    {
        const Word row = tournament_roster + i * 32;
        source_word(f, row) = source_word(f, controllers + i * 4);
        source_word(f, row + 4) = source_word(f, scores + 4 + i * 8);
        const auto format = frontend_language_text_441170(f.source.language_strings(), 31);
        std::array<std::uint8_t, 64> name{};
        const auto length = calls.format_name_46280c(f, format, i + 1, name);
        if (length == 0 || length > name.size() || name[length - 1] != 0)
            throw FormatError("tournament player name formatter returned no complete string");
        // 44E085 immediately writes the car and three settings at +16..+31.
        // Only the first eight bytes of the formatted name survive in this row.
        std::copy_n(name.begin(), std::min<Word>(length, 8), f.source.source_bytes(row + 8, 8).begin());
        source_word(f, row + 16) = source_word(f, selected_cars + i * 4);
        source_word(f, row + 20) = source_word(f, row + 24) = source_word(f, row + 28) = 0;
        count = players(f);
    }
    fill_ai_slots_44e350(f);
    source_word(f, 0x61c2d0) = source_word(f, 0x5e39d4);
    const Word lap_setting = setting(f, 0x5df63c);
    source_word(f, 0x61c2d4) = lap_setting == 1 ? 5 : lap_setting == 2 ? 9 : 3;
    prepare_tournament_race_43ac00(f);
}

void score_round(FrontendState &f)
{
    for (Word i = 0; i < players(f); ++i)
    {
        const Word result = tournament_result + 4 + i * 20;
        const Word place = source_word(f, result);
        // 43DC20 chooses the reverse grid order for the next round.
        source_word(f, scores + i * 8 + 4) = source_word(f, 0x61c354) - place + 1;
        auto &points = source_word(f, scores + i * 8);
        switch (setting(f, 0x5df640))
        {
        case 1:
            points += place == 1;
            break;
        case 2:
            points += source_word(f, 0x5fcfb8 + place * 8) + source_word(f, result + 16);
            break;
        default:
            points += source_word(f, 0x5fcfb4 + place * 8);
            break;
        }
    }
}
} // namespace

void build_multiplayer_standings_44d030(FrontendState &f)
{
    const Word count = players(f);
    for (Word i = 0; i < count; ++i)
    {
        const Word row = standings + i * 12;
        source_word(f, row) = i;
        source_word(f, row + 4) = source_word(f, scores + i * 8);
        source_word(f, row + 8) = source_word(f, scores + i * 8 + 4);
    }
    for (Word pass = count; pass > 1; --pass)
    {
        for (Word i = 1; i < pass; ++i)
        {
            const Word row = standings + (i - 1) * 12;
            Word delta = source_word(f, row + 4) - source_word(f, row + 16);
            if (!delta)
                delta = source_word(f, row + 8) - source_word(f, row + 20);
            if (std::bit_cast<std::int32_t>(delta) < 0)
                for (Word k = 0; k < 12; k += 4)
                    std::swap(source_word(f, row + k), source_word(f, row + k + 12));
        }
    }
}

void advance_multiplayer_tournament_44dd10(FrontendState &f, SourcePageFactoryServices &factory,
    SourceNavigationPageServices &pages, CampaignScoreMusic &music, SourceMode2RouteServices &calls)
{
    f.shared_platform()->require_owner_thread();
    auto &phase = source_word(f, 0x5e3794);
    auto &cursor = source_word(f, player_cursor);
    const auto push = [&](Word key, Word kind) { (void)push_frontend_page_43dfa0(f, key, kind, factory, pages, music); };
    const auto choose_controller = [&](Word controller) { source_word(f, 0x5ff4a0) = controller; };
    const auto previous_setup = [&] { return std::bit_cast<std::int32_t>(source_word(f, round_number)) > 0 ? 9u : 2u; };
    switch (phase)
    {
    case 0:
        multiplayer::reset_series(f);
        source_word(f, 0x5e3964) = source_word(f, 0x5e38f4) = 0;
        push(28, 20);
        phase = 1;
        break;
    case 1:
        choose_controller(source_word(f, 0x5e37a4));
        phase = source_word(f, 0x5fd044) ? 11 : 2;
        break;
    case 2:
        choose_controller(source_word(f, 0x5e37a4));
        push(29, 24);
        phase = 3;
        break;
    case 3:
        if (source_word(f, 0x5e3c08))
            phase = 0;
        else
        {
            multiplayer::choose_initial_track(f, calls);
            phase = 4;
        }
        break;
    case 4:
        source_word(f, 0x5e38f4) = 0;
        if (setting(f, 0x5df634) == 1)
        {
            auto &n = source_word(f, 0x5e38f8);
            n = 0;
            for (Word car = 1; car <= 20; ++car)
                if (calls.car_available_437230(f, car, source_word(f, 0x5e3790)) || setting(f, 0x5df5d4))
                {
                    source_word(f, 0x5e38fc + n * 4) = car;
                    ++n;
                }
            choose_controller(source_word(f, controllers + cursor * 4));
            push(30, 10);
            phase = 5;
        }
        else
        {
            random_multiplayer_cars_44d420(f, calls); // identical 44E2B0 leaf
            phase = 6;
        }
        break;
    case 5:
        if (source_word(f, 0x5e38f4))
        {
            if (std::bit_cast<std::int32_t>(cursor) > 0)
            {
                --cursor;
                phase = 4;
            }
            else
                phase = previous_setup();
        }
        else if (std::bit_cast<std::int32_t>(++cursor) < std::bit_cast<std::int32_t>(source_word(f, player_count)))
            phase = 4;
        else
        {
            cursor = 0;
            phase = 6;
        }
        break;
    case 6:
        source_word(f, 0x5e3964) = 0;
        if (setting(f, 0x5df638) == 1)
        {
            choose_controller(source_word(f, controllers));
            push(31, 11);
        }
        phase = 7;
        break;
    case 7:
        choose_controller(source_word(f, 0x5e37a4));
        if (!source_word(f, 0x5e3964))
        {
            start_round(f, calls);
            phase = 8;
            push(0, 25);
        }
        else if (setting(f, 0x5df634) == 0)
            phase = previous_setup();
        else
        {
            cursor = source_word(f, player_count) - 1;
            phase = 4;
        }
        break;
    case 8:
        if (source_word(f, tournament_result))
            phase = 11;
        else
        {
            score_round(f);
            phase = 9;
        }
        break;
    case 9:
        cursor = 0;
        build_multiplayer_standings_44d030(f);
        choose_controller(source_word(f, controllers + cursor * 4));
        push(32, 33);
        phase = 10;
        break;
    case 10:
        if (source_word(f, 0x5fcfec) == 1)
        {
            phase = 4;
            cursor = 0;
            random_multiplayer_track_44d4a0(f);
        }
        else if (source_word(f, 0x5fcfec) == 2)
            phase = 11;
        break;
    case 11:
        choose_controller(source_word(f, 0x5e37a4));
        request_frontend_save_page_43d500(f, 0, factory, pages, music);
        phase = 12;
        break;
    case 12:
        (void)pop_frontend_page_43eef0(f, pages, music);
        break;
    }
}
} // namespace sgn::retail

#pragma once
#include "sgn/race_session_scene.hpp"
#include "sgn/source_multiplayer_exhibition.hpp"
#include <bit>

// Shared by Quick Race (44D100) and Tournament (44DD10). Keep the original
// page variables and result buffers as their owners. No independent session.
namespace sgn::retail::multiplayer
{
using Word = std::uint32_t;
constexpr Word mode = 0x5e3790, player_count = 0x5e379c, player_cursor = 0x5e3798;
constexpr Word selected_cars = 0x5e3954, controllers = 0x5e3c0c;
constexpr Word scores = 0x5fcff0, standings = 0x5fd010, round_number = 0x5fd040;
constexpr Word max_players = 4;

inline Word players(FrontendState &f)
{
    const Word count = f.source.source_word(player_count);
    if (std::bit_cast<std::int32_t>(count) <= 0)
        return 0;
    if (count > max_players)
        throw FormatError("multiplayer roster exceeds four controller slots");
    return count;
}

inline void reset_series(FrontendState &f)
{
    auto &src = f.source;
    src.source_word(player_cursor) = src.source_word(player_count) = src.source_word(round_number) = 0;
    for (Word i = 0; i < max_players; ++i)
    {
        src.source_word(selected_cars + i * 4) = 0;
        src.source_word(scores + i * 8) = 0;
        src.source_word(scores + i * 8 + 4) = i + 1;
    }
}

// 463289. Car and track selection take AL. Tournament opponents take AH & 3.
// Both use the same generator as the race and draw once per choice.
inline Word next_random(VehicleRandom &random)
{
    random.state = random.state * 0x343fdu + 0x269ec3u;
    return (random.state >> 16) & 0x7fffu;
}

inline void choose_initial_track(FrontendState &f, SourceMode2RouteServices &calls)
{
    auto &src = f.source;
    auto &count = src.source_word(0x5e3968);
    count = 0;
    for (Word track = 1; track <= 24; ++track)
    {
        // Both retail paths also call 43D0A0, which always returns zero.
        if (calls.track_available_4371c0(f, track, src.source_word(mode)) || persistence_word(src.persistence.bytes, 0x74))
        {
            src.source_word(0x5e396c + count * 4) = track;
            ++count;
        }
    }
    random_multiplayer_track_44d4a0(f);
}

// 43AA50 and 43AC00 share these settings. The number of views is determined
// by human players, even if a tournament fills the six-car grid with AI.
inline FrontendLaunchWorld prepare_split_race(FrontendState &f, Word track, Word laps, Word humans)
{
    auto launch = frontend_launch_world(f);
    clear_frontend_race_selection(launch);
    auto &options = launch.options;
    options.render_b = options.demo_override = 0;
    options.start_delay = 4;
    launch.state.track_index = track - 1;
    options.texture = f.source.source_word(0x5fcb84 + track * 24);
    options.music = f.source.source_word(0x5fcb78 + track * 24);
    options.laps = laps;
    options.game_type = 2;
    options.race_mode = 1;
    launch.state.prepared = 1;
    options.record = 7200;
    options.record_f004 = 36000;
    options.record_f008 = options.record_f00c = 0;
    options.split = humans >= 2 && humans <= max_players ? humans : 0;
    return launch;
}

inline void select_view(FrontendLaunchWorld &launch, Word player, Word grid)
{
    if (player == 0)
        launch.trial.split_selection = grid;
    else if (player <= launch.other_selected_vehicles.size())
        launch.other_selected_vehicles[player - 1] = grid;
    else
        throw FormatError("multiplayer driver has no split-screen view slot");
}
} // namespace sgn::retail::multiplayer

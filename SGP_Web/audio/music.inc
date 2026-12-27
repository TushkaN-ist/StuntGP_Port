#include "sgn/vita_race_music.hpp"
#include <algorithm>
#include <cmath>
#include <emscripten.h>

namespace sgn::vita
{
namespace
{
EM_JS(void, web_track_start, (const void *id, unsigned track, int loop), {
    Module['gameAudio'].start(id, track, !!loop);
});
EM_JS(void, web_track_levels, (const void *id, double left, double right), {
    Module['gameAudio'].levels(id, left, right);
});
EM_JS(int, web_track_finished, (const void *id), {
    return Module['gameAudio'].finished(id) ? 1 : 0;
});
EM_JS(void, web_track_pause, (const void *id, int paused), {
    Module['gameAudio'].pause(id, !!paused);
});
EM_JS(void, web_track_stop, (const void *id), {
    Module['gameAudio'].stop(id);
});
}

RaceMusic::RaceMusic() = default;
RaceMusic::~RaceMusic() { if (active_) web_track_stop(this); }
bool RaceMusic::finished() const { return active_ && web_track_finished(this); }
void RaceMusic::pause(bool paused) { if (active_) web_track_pause(this, paused); }
int RaceMusic::set_volume_db(int volume) { return apply_levels(volume, pan_db_); }
int RaceMusic::set_pan_db(int pan) { return apply_levels(volume_db_, pan); }

bool RaceMusic::start(const std::filesystem::path &, std::uint32_t track, bool loop, int initial_volume_db)
{
    if (active_ || track < 2 || track > 23) return false;
    active_ = true;
    web_track_start(this, track, loop);
    apply_levels(initial_volume_db, 0);
    return true;
}

int RaceMusic::apply_levels(int volume, int pan)
{
    // Match the native attenuation curve, including independent channel pan.
    const auto channel = [](int db) {
        return db <= -10000 ? 0.0 : std::pow(10.0, std::min(db, 0) / 2000.0);
    };
    volume_db_ = volume;
    pan_db_ = pan;
    if (active_)
        web_track_levels(this, channel(volume - std::max(0,pan)), channel(volume + std::min(0,pan)));
    return 0;
}
}

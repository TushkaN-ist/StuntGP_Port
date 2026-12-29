// One tick of the Vita race, including the timed and solo variants.
// The PSP launcher owns timing and disk I/O. There is no frame pacing here.
#include "sgn/playable_driver.hpp"
#include "sgn/retail_camera_frame_session.hpp"
#include "sgn/source_application_literals.hpp"
#include <bit>
#include <cmath>
#include <cstdio>
#include <memory>

#include "../play/drivers.hpp"
#include "../play/network.hpp"
#include "../play/player.hpp"
#include "../play/effects.hpp"
#include "../play/frontend.hpp"
#include "sgn/retail_audio_maintenance.hpp"
extern void (*psp_race_grid)(sgn::retail::RaceSessionState &);
#define SGP_RETAIL "ms0:/PSP/GAME/SGPPLAY/retail"

namespace {
using namespace sgn;
using namespace sgn::retail;

char failure[240]{};
const char *stage = "start";


RaceSessionLaunch launch_options()
{
    RaceSessionLaunch launch;
    launch.level_name = "TRACK24";
    launch.mode = SessionMode::normal_race;
    launch.random_seed = 1;
    launch.width = 480;
    launch.height = 272;
    // Vita streams the backing track outside the legacy music path.
    launch.music_percent = 0;
    sgpplay::configure_race(launch);
    launch.master_gain = sgpaudio::mode ? .375f : 0.f;
    launch.sound_percent = sgpaudio::mode ? 100 : 0;
    return launch;
}

// Keep the countdown and notice IDs in their original owner without loading
// fourteen full RGBA overlay images or invoking a graphics API.
struct Overlay final : RaceTextureReplacement
{
    RaceSessionState &world;
    explicit Overlay(RaceSessionState &s) : world(s) {}
    std::uint32_t selected_overlay_texture() const override
    {
        return world.source_overlay_selection_61b634;
    }
    void replace_source_texture(std::uint32_t slot, std::uint32_t id) override
    {
        if (slot == 15)
            world.source_overlay_selection_61b634 = id;
    }
};

struct Race
{
    SourceApplicationLiteralData literals;
    RaceSession session{PreviewHostEntry{}, SGP_RETAIL, launch_options(), literals};
    RaceSessionState &s = session.state();
    Overlay overlays{s};
    PlayableDriver driver{session, overlays, {}};
    VehicleWorldTickAudit stages{};
    SessionWorldTickAudit audit{};
    unsigned player{}, active{}, contacts{}, steps{}, contact_mask{}, step_mask{};
    unsigned required{},expected{};
    unsigned driving{}, ai_mask{}, ai_calls{}, moving_mask{}, checksum{0x53475031};

    Race()
    {
        stage = "grid";
        const auto &pad = s.controls.controllers[0];
        if (session.readiness() != RaceSessionReadiness::preview_ready ||
            session.track_pmd().empty() ||
            s.split_setting ||
            s.scene_mode != 1 || s.hud_block || s.frame_pause ||
            pad.active != 1 || pad.vehicle >= 6 ||
            session.level_name() != (sgpplay::track_id()==25 ? "CHALL1" : "TRACK"+std::to_string(sgpplay::track_id())) ||
            s.selection[pad.vehicle].model!=sgpplay::model_id() ||
            s.selection[pad.vehicle].control!=0 ||
            s.level.game_type<2 || s.level.game_type>4 ||
            s.clock.race_mode!=(s.level.game_type==4 ? 3u:1u) ||
            bool(s.audio_driver.initialized) != bool(sgpaudio::mode))
            throw FormatError("unexpected race grid, vehicle or audio configuration");
        player = pad.vehicle;
        if (sgpplay::drivers::active()) {
            const auto &seats = sgpplay::drivers::roster;
            if (s.level.game_type!=2 || player!=sgpplay::drivers::slot(seats.local) ||
                s.controls.controllers[1].active)
                throw FormatError("invalid local network driver");
            for (unsigned i=0; i<seats.count; ++i) {
                const auto slot=sgpplay::drivers::slot(i);
                if (slot>=6 || s.selection[slot].control!=0 || s.vehicles.race[slot].active!=1 ||
                    s.selection[slot].model!=seats.model[i])
                    throw FormatError("invalid network driver on grid");
            }
        }
        // The extra TT slots are replay storage. Don't simulate their
        // temporary grid placements during the four pending start ticks.
        if (s.level.game_type==4) {
            for (unsigned i=1;i<6;++i) s.vehicles.race[i].active=0;
            if (!s.trial_selection.availability[1]) s.ghosts.reference_completed=0;
        }
        // Practice supports one to six vehicles. Validate the actual launch
        // selection, not the number of storage slots in a full grid.
        required=1u<<player;
        if(s.level.game_type==2) {
            for(unsigned i=0;i<6;++i)if(s.selection[i].kind==2)required|=1u<<i;
        }
        expected=std::popcount(required);
        for (const auto &car : s.vehicles.race)
            active += car.active == 1;
        if (s.vehicles.race[player].active!=1 || (s.level.game_type==2 && active!=expected) ||
            (s.level.game_type==3 && active!=1))
            throw FormatError("incorrect number of active race entries");
        stages.context = this;
        stages.before_stage = [](void *ptr, std::uint32_t address, unsigned slot) noexcept {
            if (slot >= 6) return;
            auto &race = *static_cast<Race *>(ptr);
            if (address == 0x409b60) {
                race.contact_mask |= 1u << slot;
                ++race.contacts;
            }
            if (address == 0x418830) {
                race.step_mask |= 1u << slot;
                ++race.steps;
            }
        };
        audit.vehicle = &stages;
    }

    unsigned advance()
    {
        if (s.clock.game_mode != 1 && s.clock.phase == 2) {
            ++driving;
        }
        const auto before = s.simulation_tick;
        contact_mask = step_mask = 0;
        auto camera = camera_frame_world(session);
        camera_frame_begin_outer(camera);
        if (sgpplay::drivers::active()) {
            for (unsigned i=0; i<6; ++i) {
                if (!sgpplay::drivers::replica(i)) continue;
                auto &r = s.vehicles.race[i];
                // Replicas still participate in contacts, ranking, sound and
                // visual effects. Only the owner may count a lap or finish.
                // Both progression passes gate lap completion on this latch.
                r.progress_crossing = 1;
                r.control_enabled = 0;
                r.respawn_requested = 0;
                s.vehicles.physics[i].input = {};
            }
        }
        driver.tick(sgpplay::input(), &audit);
        if (s.audio_driver.initialized) {
            auto audio=session.audio_view();
            audio_recycle_duplicates(audio);
            audio_advance_sound_gain(s.audio_level);
        }
        sgpplay::observe(session);
        // Replayed ghosts are deliberately excluded from contact and physics.
        // 443115 also deactivates the unused Time Trial slots on the fly.
        if (s.simulation_tick != before + 1 || (contact_mask & required)!=required ||
            (step_mask & required)!=required)
            throw FormatError("incomplete race world step");
        active = 0;
        for (unsigned i = 0; i < 6; ++i) {
            const auto &p = s.vehicles.physics[i];
            const auto &r = s.vehicles.race[i];
            if (r.active!=1) continue;
            ++active;
            if (!std::isfinite(p.position.x) || !std::isfinite(p.position.y) ||
                !std::isfinite(p.position.z) || !std::isfinite(p.speed) ||
                !std::isfinite(r.progress))
                throw FormatError("nonfinite car state");
            if (driving && std::abs(p.speed) > 5.f) moving_mask |= 1u << i;
            checksum = std::rotl(checksum, 5) ^ std::bit_cast<unsigned>(p.speed);
            checksum = std::rotl(checksum, 7) ^ std::bit_cast<unsigned>(r.progress);
        }
        if ((s.level.game_type==2 && active!=expected) || s.vehicles.race[player].active!=1)
            throw FormatError("lost an active car");
        return checksum | 1u;
    }
};

std::unique_ptr<Race> race;

void fail(const char *error)
{
    std::snprintf(failure, sizeof failure, "ERROR stage=%s tick=%u %s", stage,
                  race ? unsigned(race->s.simulation_tick) : 0u, error);
}
} // namespace

extern "C" void psp_race_stage(const char *name) {
    stage = name;
    sgpplay::net::load_stage(name);
}
sgn::retail::RaceSession &gu_session() { return race->session; }
unsigned race_music_track() { return sgpplay::selected_music(); }
void release_race() { race.reset(); }


// Replicated cars use their owner's state. Only locally simulated bots need AI.
extern bool (*psp_race_use_ai)(const void *, unsigned, bool) noexcept;
static bool use_ai(const void *physical, unsigned slot, bool opponent) noexcept
{
    (void)physical;
    // Keep the stock pre-start path for the pad, then let only the rivals steer.
    if (!race || !opponent || slot==race->player || sgpplay::drivers::human(slot) ||
        sgpplay::drivers::replica(slot)) return false;
    race->ai_mask |= 1u << slot;
    ++race->ai_calls;
    return true;
}

extern "C" int race_init()
{
    failure[0] = 0;
    stage = "session";
    try {
        race.reset();
        psp_race_grid = sgpplay::configure_grid;
        race = std::make_unique<Race>();
        psp_race_use_ai = use_ai;
        stage = "simulation";
        return 0;
    } catch (const std::exception &e) {
        fail(e.what());
    } catch (...) {
        fail("unknown initialization failure");
    }
    return 1;
}

extern "C" unsigned race_tick()
{
    if (!race || failure[0]) return 0;
    try {
        return race->advance();
    } catch (const std::exception &e) {
        fail(e.what());
    } catch (...) {
        fail("unknown tick failure");
    }
    return 0;
}

extern "C" void race_report(char *dst, unsigned size)
{
    if (!dst || !size) return;
    if (!race || failure[0]) {
        std::snprintf(dst, size, "%s", failure[0] ? failure : "uninitialized");
        return;
    }
    const auto &b = *race;
    const auto &s = b.s;
    const auto &r = s.vehicles.race;
    // Track progress is in percent of one lap. Log hundredths as integers.
    std::snprintf(dst, size,
        "%s tick=%u active=%u driving=%u ai_mask=%02x moving_mask=%02x "
        "progress_x100=%d,%d,%d,%d,%d,%d steps=%u contacts=%u ai_calls=%u "
        "mode=%u phase=%u player=%u laps=%u hash=%08x",
        b.session.level_name().data(),unsigned(s.simulation_tick), b.active, b.driving, b.ai_mask, b.moving_mask,
        int(r[0].progress * 100), int(r[1].progress * 100), int(r[2].progress * 100),
        int(r[3].progress * 100), int(r[4].progress * 100), int(r[5].progress * 100),
        b.steps, b.contacts, b.ai_calls, unsigned(s.clock.game_mode), unsigned(s.clock.phase),
        b.player, unsigned(s.clock.lap_count), b.checksum);
}

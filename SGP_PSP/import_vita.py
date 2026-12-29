"""Refresh the PSP engine and its header subset from the Vita source tree."""
from common import *
import re

def transform(path, text):
    name = Path(path).name
    # Vita's native networking adapter has its own lifecycle. Keep the PSP
    # adapter below and preserve the original anchors across source imports.
    text = re.sub(r"(?ms)^[ \t]*#if defined\(__VITA__\) // VITA_NET\n.*?^[ \t]*#endif // VITA_NET(?:\n|$)", "", text)
    # Keep one camera, countdown and listener. Remote drivers must also pass
    # find_controller() during contact, recovery and stunt calculations.
    if name in ("retail_normal_race_lifecycle.cpp", "race_session_vehicle_world.cpp",
                "vehicle_tick_composition.cpp", "vehicle_score.cpp", "vehicle_stunt_awards.cpp",
                "vehicle_progression.cpp", "vehicle_prestart_progression.cpp", "vehicle_reset_tick.cpp"):
        text = '#include "../../play/drivers.hpp"\n'+text
        def network_hook(anchor, replacement):
            if text.count(anchor)!=1:
                raise ValueError(f"Check network driver boundary in {name}")
            return text.replace(anchor,replacement)
        if name == "vehicle_prestart_progression.cpp":
            anchor = "    const auto active = count_active_vehicles(world.race);"
            text = network_hook(anchor, """    // SGPN records only actual crossings. With one human left, the
    // offline penalty pass would also classify every unfinished CPU.
    if (sgpplay::drivers::active())
        return;
""" + anchor)
        if name == "vehicle_reset_tick.cpp":
            text = network_hook("    if (race.respawn_requested == 1)", """    // A predicted contact can briefly land outside the road. Only the
    // car's owner may move it back to the track and choose the reset pose.
    if (sgpplay::drivers::replica(world.current))
        race.respawn_requested = 0;
    if (race.respawn_requested == 1)""")
        if name == "retail_normal_race_lifecycle.cpp":
            text = network_hook("        tick_vehicle_notice(race);", """        tick_vehicle_notice(race);
        if (sgpplay::drivers::active())
        {
            // Hold the grid and start the timers once. All network cars
            // need the same countdown for 40E550 and launch boost.
            tick_race_countdown(race);
            const auto &local = race.race[controller.vehicle];
            for (unsigned seat=0; seat<sgpplay::drivers::roster.count; ++seat)
            {
                auto &driver = race.race[sgpplay::drivers::slot(seat)];
                driver.start_countdown = local.start_countdown;
                driver.automatic_drive = local.automatic_drive;
            }
            continue; // network results wait for all human finishers
        }""")
        if name == "race_session_vehicle_world.cpp":
            anchor = "class SessionSteps final : public WorldSteps, public RankingAnnouncements"
            text = network_hook(anchor, """// The engine's four local controllers own cameras and HUD slots. Only
// the current car needs an identity for contact and stunt logic. Borrow
// a spare controller for this call and preserve the inversion camera mode
// per car. No remote is active during camera, HUD or ranking passes.
struct RemoteControl
{
    contact::player::Controller *pad{};
    RemoteControl(RaceSessionState &s, unsigned slot)
    {
        if (!sgpplay::drivers::remote(slot)) return;
        pad = &s.controls.controllers[1];
        pad->vehicle = slot;
        pad->camera.mode = sgpplay::drivers::roster.camera_mode[slot];
        pad->active = 1;
    }
    ~RemoteControl()
    {
        if (!pad) return;
        sgpplay::drivers::roster.camera_mode[pad->vehicle] = pad->camera.mode;
        pad->active = 0;
    }
};
""" + anchor)
            for address in ("0x409b60","0x418830"):
                anchor = f"        stage({address}, current);"
                text = network_hook(anchor,anchor+"\n        RemoteControl remote(s, current);")
        if name == "vehicle_tick_composition.cpp":
            text = network_hook("    if (rail_audit.lens_controller)",
                "    if (rail_audit.lens_controller && !sgpplay::drivers::remote(current))")
            text = network_hook("    update_vehicle_audio(w.audio, current); // 418904", """    // Only the local PSP owns a listener. Remote cars use positional sound.
    const bool remote_driver = sgpplay::drivers::remote(current);
    if (remote_driver)
        controls.controllers[1].active = 0;
    update_vehicle_audio(w.audio, current); // 418904
    if (remote_driver)
        controls.controllers[1].active = 1;""")
        if name == "vehicle_score.cpp":
            # Keep all popup lifetimes: their sparkle particles consume the
            # race RNG. Only the local HUD should emit the two chimes.
            sound = """    state.sound_class = 6;
    state.sound_id = category <= 2 ? 47u : 46u;
    state.sound_volume = 192;
    context.audio.play(state.sound_id, state.sound_volume);"""
            text = network_hook(sound, "    if (!sgpplay::drivers::remote(vehicle_id))\n    {\n"
                + "\n".join("    "+line for line in sound.splitlines()) + "\n    }")
        if name == "vehicle_stunt_awards.cpp":
            anchor = "    audio.play_chain(stunt_tables::chain_sounds[s.stunt.displayed_chain_count]);"
            text = network_hook(anchor, "    if (!sgpplay::drivers::remote(id))\n    "+anchor)
        if name == "vehicle_progression.cpp":
            text = network_hook("if (race.event7678 == 90)",
                "if (race.event7678 == 90 && !sgpplay::drivers::remote(c.current))")
    if name in ("source_listener_value.hpp", "audio_music_buffer.hpp",
                "track_contact.hpp", "track_contact.cpp", "contact_sphere_cast.cpp"):
        text = text.replace("defined(__VITA__)", "(defined(__VITA__) || defined(__PSP__))")
        text = text.replace("#ifdef __VITA__", "#if defined(__VITA__) || defined(__PSP__)")
    if name == "host_profiler.hpp":
        text = text.replace("bool scopes_enabled() noexcept;", "inline bool scopes_enabled() noexcept { return false; }")
    if name == "race_session.cpp":
        anchor = "r.geometry = contact::decode_track_collision(r.pmd);"
        text = text.replace(anchor, anchor+"\n    contact::prepare_static_contact_faces(r.geometry);")
        # The playable frontend supplies the real grid and garage settings
        # before the stock loader binds resources. Benchmarks leave it null.
        text = text.replace("namespace sgn::retail\n",
                            "void (*psp_race_grid)(sgn::retail::RaceSessionState &) = nullptr;\n\n"
                            "namespace sgn::retail\n", 1)
        text = text.replace("if (launch.mode == SessionMode::normal_race)",
                            "if (!psp_race_grid && launch.mode == SessionMode::normal_race)")
        # PSP gameplay draws the level through GU. Only the reference
        # loader needs the desktop renderer's polygon arena and lease.
        for call in ("allocate_world_polygon_frame(s.polygon_frame);",
                     "attach_world_polygon_level(s.polygon_frame);"):
            text = text.replace("    " + call, "    if (!psp_race_grid) " + call)
        anchor = "    s.options.record = plan.level.lap_record_ticks;"
        text = text.replace(anchor, anchor+"\n    if (psp_race_grid) psp_race_grid(s);")
    if name == "race_session_vehicle_world.cpp":
        anchor = "    trace(0x418970);\n    update_vehicle_audio(vehicle_audio, current);"
        text = text.replace(anchor,
            "    trace(0x418970);\n"
            "    // TT ghosts replay poses without the live inputs needed by vehicle sounds.\n"
            "    if (s.level.game_type != 4 || current == 0)\n"
            "        update_vehicle_audio(vehicle_audio, current);", 1)
        anchor = "    trace(0x418993);"
        text = text.replace(anchor,
            "    // Ghosts bypass world_contacts. Their replay does not carry the contact\n"
            "    // data required by launch, tire and landing effects, skids or shadows.\n"
            "    if (s.level.game_type == 4) return;\n"+anchor, 1)
        anchor = "    void vehicle_step(unsigned current) override\n    {"
        text = text.replace(anchor, anchor+"""
        // The last playback frame stops the recording after world_contacts
        // has already skipped this vehicle. Retire a finished TT ghost here,
        // before it can enter physics without contacts or loop another lap.
        if (s.level.game_type == 4 && current != 0)
        {
            s.vehicles.race[current].active = 0;
            for (auto &role : s.ghosts.roles)
                if (role.vehicle == current) role.active = 0;
            return;
        }""", 1)
    if Path("race/patch.py").exists():
        from race.patch import transform as patch_race
        text = patch_race(path, text)
    return text

def refresh():
    entries = {"src/"+name for name in Path("race/sources.txt").read_text().split()}
    entries.update(Path("race/headers.txt").read_text().split())
    for rel in sorted(entries):
        original = VITA / rel
        text = original.read_text(encoding="utf-8-sig")
        save(Path("source") / rel, transform(rel, text))
    print("Imported", len(entries), "Vita files")

if __name__ == "__main__":
    refresh()

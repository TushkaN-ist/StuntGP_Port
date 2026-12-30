"""Adapt generated copies of the Vita session for the PSP race."""


def _replace_block(text: str, first: str, end: str, replacement: str) -> str:
    start = text.index(first)
    stop = text.index(end, start)
    return text[:start] + replacement + text[stop:]


def transform(path: str, text: str) -> str:
    path = path.replace("\\", "/")
    if path in ("src/race_session.cpp", "src/assets.cpp", "src/race_session_platform.cpp"):
        # Select the serial indexed WAD loader, early bank initialization and
        # muted audio path. These files contain no Vita kernel calls.
        text = text.replace("#if defined(__VITA__)", "#if 1 // PSP headless preview")
        text = text.replace("sgn_vita_boot_stage", "psp_race_stage")
        if path == "src/assets.cpp":
            text = text.replace("#include <future>", "")

    elif path == "src/playable_driver.cpp":
        anchor = "    input.stunt = byte(keys.stunt);"
        if text.count(anchor) != 1:
            raise ValueError("Check PSP stunt button mapping after Vita refresh")
        text = text.replace(anchor, anchor + """
    // The retail pad assigns the same button to actions 5, 6 and 7.
    // The vehicle decides when to use rear lock and ramps steering itself.
    input.rear_lock = input.stunt;
    input.steering_boost = input.stunt;""")

    elif path == "src/vehicle_ai_automatic.cpp":
        # The PSP decides which seats need AI after initializing the drivers.
        namespace = "\nnamespace sgn::retail\n"
        condition = "        if (p.upgrade_active == 0)\n"
        if text.count(namespace) != 1 or text.count(condition) != 1:
            raise ValueError("Check PSP AI selection after Vita refresh")
        # A null hook preserves the original controller selection.
        text = text.replace(namespace,
            "bool (*psp_race_use_ai)(const void *, unsigned, bool) noexcept = nullptr;\n" + namespace)
        text = text.replace(condition,
            "        if (psp_race_use_ai ? !psp_race_use_ai(&p, unsigned(self), p.upgrade_active != 0)\n"
            "                            : p.upgrade_active == 0)\n")

    elif path == "src/race_session_iteration.cpp":
        # Preserve the countdown without ever opening a music stream.
        text = text.replace('#include "sgn/source_music_calls.hpp"', "")
        text = _replace_block(
            text, "    if (session.shared_platform()->source_construction_only_entry())",
            "\n}", "    if (s.startup.start_delay_ticks) --s.startup.start_delay_ticks;")

    elif path == "src/retail_normal_race_lifecycle.cpp":
        # 4447B5, as in Vita's source_race_lifecycle.cpp. The preview
        # adapter hardcoded the third-place sound for all three positions.
        text = text.replace("w.race.presentation.sound(19, 255);",
                            "w.race.presentation.sound(21u - r.finish_state, 255);")

    elif path == "src/race_session_lifecycle.cpp":
        text = text.replace('#include "sgn/source_music_calls.hpp"', "")
        text = _replace_block(
            text, "    void music(std::uint32_t track", "    void fade_music()",
            "    void music(std::uint32_t, std::uint32_t) override {}\n")

    elif path == "src/vita_win32_platform_stubs.cpp":
        # Only the existing no-device audio interfaces are required.
        text = _replace_block(
            text, '#include "sgn/window_input_owner.hpp"', "namespace sgn\n",
            '#include "sgn/source_audio_primary_format.hpp"\n\n')
        text = text.partition("namespace sgn::retail\n")[0]
    return text

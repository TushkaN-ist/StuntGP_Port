"""Redirect the Vita mixer's output port and WAV stream in the staged sources."""
from pathlib import Path


def transform(path: Path, text: str) -> str:
    here = Path(__file__).parent
    if path.name == "vita_audio.cpp":
        return (here/"music.inc").read_text(encoding="utf-8")
    if path.name == "vita_race_music.hpp":
        # Retain the public API consumed by the ordinary music control code.
        return text[:text.index("    bool finished()")] + """\
    bool finished() const;
    void pause(bool paused);

  private:
    bool active_{};
    int volume_db_{}, pan_db_{};
    int apply_levels(int volume, int pan);
};
}
"""
    if path.name == "vita_audio_output.hpp":
        return """#pragma once
#include <atomic>
#include <cstdint>
namespace sgn::vita
{
""" + text[text.index("struct OutputCadence"):]
    if path.name != "vita_effects.cpp":
        return text

    def section(start: str, end: str, replacement: str) -> None:
        nonlocal text
        a = text.index(start)
        b = text.index(end, a)
        text = text[:a] + replacement + text[b:]

    section("#include <psp2/audioout.h>", "#include <algorithm>", "#include <emscripten.h>\n")
    # Render on the same thread as the game. Preserve the 128-voice mixer,
    # its resampling, voice lifetimes, gain and the catalog-loading path.
    section("struct MixerLock", "float amplitude(", (here/"effects.inc").read_text(encoding="utf-8"))
    section("struct WindowsAudioDevice::Impl", "    std::array<Voice", """\
struct WindowsAudioDevice::Impl final : WebMixer
{
""")
    section("    std::atomic<bool> stopping", "    float master;", "    int port{-1};\n")
    text = text.replace("void render(std::array<std::int16_t, frames * 2> &output)",
                        "void render(StereoBlock &output) override")
    text = "".join(line for line in text.splitlines(True) if "std::lock_guard" not in line)
    section("    static int output_thread", "\n};\nWindowsAudioDevice::WindowsAudioDevice", """\
    bool start()
    {
        if (port < 0)
        {
            mixers.push_back(this);
            port = 0;
        }
        return true;
    }
    ~Impl() { std::erase(mixers, this); }""")
    return text.replace("impl_->thread >= 0 && !impl_->failed.load()", "impl_->port >= 0")

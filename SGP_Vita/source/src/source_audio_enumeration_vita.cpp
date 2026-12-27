#include "sgn/source_audio_enumeration_native.hpp"

namespace sgn::retail
{
AudioResult Win32SourceAudioEnumeration::enumerate(AudioEnumerationReceiver &receiver)
{
    // The platform has one default stereo output. The backend opens its
    // SceAudio port during device creation, after enumeration.
    (void)receiver.visit_ansi(std::nullopt, "PS Vita stereo output");
    return 0;
}
} // namespace sgn::retail

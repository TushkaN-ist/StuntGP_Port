#pragma once
#include "sgn/retail_audio_initialize.hpp"
#if defined(__VITA__)
// Vita host: no device enumeration exists (SceAudio owns the fixed output
// device). The class keeps its name and surface; enumerate reports the
// DirectSound no-driver result so the recovered stage records its failure
// outcome exactly as on a host without a sound device.
namespace sgn::retail
{
class Win32SourceAudioEnumeration final : public AudioEnumerationPlatform
{
  public:
    Win32SourceAudioEnumeration() = default;
    AudioResult enumerate(AudioEnumerationReceiver &) override;
};
} // namespace sgn::retail
#else
#include <windows.h>
#include <mmreg.h>
#include <dsound.h>

namespace sgn::retail
{
// Exact SDK A entry, independent of the project's UNICODE setting. An explicit
// entry parameter permits authored ABI/failure receiving without substituting
// device lists in production. The default is the actual import, not MMDevice.
using DirectSoundEnumerateAEntry = decltype(&::DirectSoundEnumerateA);
class Win32SourceAudioEnumeration final : public AudioEnumerationPlatform
{
    DirectSoundEnumerateAEntry entry_;

  public:
    explicit Win32SourceAudioEnumeration(DirectSoundEnumerateAEntry entry = &::DirectSoundEnumerateA);
    AudioResult enumerate(AudioEnumerationReceiver &) override;
};
} // namespace sgn::retail
#endif

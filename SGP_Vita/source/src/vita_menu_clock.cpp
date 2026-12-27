#include "sgn/source_cold_time.hpp"
#include "sgn/source_host_pacing.hpp"
#include <algorithm>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>

namespace sgn::retail {
#include "source_host_tick_due.inl"
SourceHostLoadingPacedCounter::SourceHostLoadingPacedCounter(
    FrontendPerformanceCounter &inner, const RetailTickClock &clock,
    const std::uint32_t &a, const std::uint32_t &b)
    : inner_(inner), clock_(clock), fixed_mode_a_(a), fixed_mode_b_(b) {}
SourceHostLoadingPacedCounter::~SourceHostLoadingPacedCounter() = default;
std::uint64_t SourceHostLoadingPacedCounter::frequency() {
  return inner_.frequency();
}
std::uint64_t SourceHostLoadingPacedCounter::counter() {
  for (;;) {
    const auto now = inner_.counter();
    const auto left =
        source_host_counts_until_tick(clock_, static_cast<std::uint32_t>(now));
    if (!left || fixed_mode_a_ == 1 || fixed_mode_b_ == 1)
      return now;
    sceKernelDelayThread(static_cast<unsigned>(
        std::clamp<std::uint64_t>(left * 1000000ull / frequency(), 1, 16667)));
  }
}
Win32SourceColdTimePlatform::Win32SourceColdTimePlatform(
    std::optional<std::string> tz)
    : tz_snapshot_(std::move(tz)) {}
static SourceSystemTime read_time(bool local) {
  SceDateTime d{};
  if ((local ? sceRtcGetCurrentClockLocalTime(&d)
             : sceRtcGetCurrentClock(&d, 0)) < 0)
    throw std::runtime_error("Vita clock read failed");
  return {
      d.year,
      d.month,
      static_cast<std::uint16_t>(sceRtcGetDayOfWeek(d.year, d.month, d.day)),
      d.day,
      d.hour,
      d.minute,
      d.second,
      static_cast<std::uint16_t>(d.microsecond / 1000)};
}
void Win32SourceColdTimePlatform::get_local_time(SourceSystemTime &out) {
  out = read_time(true);
}
void Win32SourceColdTimePlatform::get_system_time(SourceSystemTime &out) {
  out = read_time(false);
}
std::uint32_t Win32SourceColdTimePlatform::get_time_zone_information(
    SourceTimeZoneInformation &out) {
  SceRtcTick utc{}, local{};
  if (sceRtcGetCurrentTick(&utc) < 0 ||
      sceRtcConvertUtcToLocalTime(&utc, &local) < 0)
    return 0xffffffffu;
  out = {};
  out.bias = static_cast<std::int32_t>((static_cast<std::int64_t>(utc.tick) -
                                        static_cast<std::int64_t>(local.tick)) /
                                       60000000);
  return 0;
}
const char *Win32SourceColdTimePlatform::read_tz_46c764() {
  return tz_snapshot_ ? tz_snapshot_->c_str() : nullptr;
}
std::unique_ptr<char[]>
Win32SourceColdTimePlatform::allocate_tz_copy(std::size_t n) {
  return std::unique_ptr<char[]>(new (std::nothrow) char[n]);
}
SourceNameConversion Win32SourceColdTimePlatform::convert_zone_name(
    std::uint32_t, const std::array<char16_t, 32> &s,
    std::array<char, 64> &out) {
  auto last = std::find(s.begin(), s.end(), u'\0');
  if (last == s.end())
    return {0, false};
  bool replaced = false;
  std::size_t n = 0;
  for (auto it = s.begin(); it != last; ++it) {
    replaced |= *it > 127;
    out[n++] = *it <= 127 ? static_cast<char>(*it) : '?';
  }
  out[n] = '\0';
  return {static_cast<int>(n + 1), replaced};
}
} // namespace sgn::retail

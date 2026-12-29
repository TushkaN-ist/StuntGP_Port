// MASM x64 -> C port (PS Vita / ARM): source_replay_normalize_x64.asm —
// normalize a signed 3-byte vector to length 127 (43B470).
// x87 detail kept: X multiplies the EXTENDED reciprocal while Y/Z use the
// float32-rounded reciprocal word ([rsp+8] FST); every component truncates
// through the 462860 FISTP (indefinite low byte for the zero vector's NaNs).
#include <bit>
#include <cmath>
#include <cstdint>

extern "C" void sgn_replay_normalize_43b470_port(signed char *v) noexcept
{
    const double x = static_cast<std::int8_t>(v[0]);
    const double y = static_cast<float>(static_cast<std::int8_t>(v[1])); // FSTP word (exact)
    const double z = static_cast<float>(static_cast<std::int8_t>(v[2])); // FST word (exact)
    const double length = std::sqrt(z * z + y * y + x * x); // z^2+y^2, then +x^2
    const double inv = 127.0 / length;                      // FDIVR against binary64 127
    const float inv_r = static_cast<float>(inv);            // the rounded reciprocal word
    const auto component = [](double value) noexcept {
        if (value != value) return static_cast<signed char>(0); // NaN -> indefinite low
        if (value >= 9223372036854775808.0 || value < -9223372036854775808.0)
            return static_cast<signed char>(0);
        return static_cast<signed char>(static_cast<std::int64_t>(value));
    };
    v[0] = component(inv * x);            // extended reciprocal
    v[1] = component(inv_r * y);          // rounded reciprocal
    v[2] = component(inv_r * z);          // rounded reciprocal
}

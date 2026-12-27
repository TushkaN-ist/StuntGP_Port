// MASM x64 -> C port (PS Vita / ARM): source_cold_vehicle_state_x64.asm —
// cold-start vehicle state curves.
//
// template_40a3e9: copies 20 words through the destination pointer table,
// then X+add into slot 8, slot1+slot9, slot2+slot10 (the reads see the
// copied words); the name scan returns strlen+1 or 0 at the extent boundary
// (no Z store then).
//
// torque_40a160: running total/step stay live on the x87 stack; every
// out[i] = float32(sqrt(total)) BEFORE the step adjustment of the same
// iteration. Step rules: i<=32 keep; 33..63 step -= 0.0009765625 (binary64),
// negative step flips to -0.0025f; i>=76 step -= 0.0003f. The accumulation
// order (total += step each iteration, then adjustments) is preserved.
//
// turbo_40a71b: out[i] = float32(i * (1/128)). launch: out = in * 25.
// friction_40a82d: i < 51.2f -> 1.0f else 0.4f (FCOMP int-as-double edge).
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace
{
constexpr double cold_zero = 0.0;                                       // 0
constexpr double cold_step = std::bit_cast<float>(0x3cb66666u);         // 0.022265624f
constexpr double cold_step_decrement = std::bit_cast<double>(0x3f50000000000000ULL); // 0.0009765625
constexpr double cold_negative_step = std::bit_cast<float>(0xbb23d70au); // -0.0025f
constexpr double cold_late_decrement = std::bit_cast<float>(0x399d4952u); // 0.0003f
constexpr double cold_inverse128 = std::bit_cast<float>(0x3c000000u);   // 0.0078125f
constexpr double cold_launch_scale = std::bit_cast<float>(0x41c80000u); // 25.0f
constexpr double cold_friction_limit = std::bit_cast<float>(0x424ccccdu); // 51.2f
} // namespace

extern "C" std::uint32_t sgn_cold_template_40a3e9_port(const void *pose, void *const *targets,
                                                       const void *name_bytes, std::uint32_t extent) noexcept
{
    const auto *source = static_cast<const unsigned char *>(pose);
    const auto *name = static_cast<const char *>(name_bytes);
    const auto read_float = [](const void *p) {
        float value;
        std::memcpy(&value, p, sizeof(value));
        return static_cast<double>(value);
    };
    const auto store_sum = [](void *p, double sum) {
        const float rounded = static_cast<float>(sum);
        std::memcpy(p, &rounded, sizeof(rounded));
    };
    const double x_base = read_float(source);
    for (unsigned i = 0; i < 20; ++i)
        std::memcpy(targets[i], source + sizeof(float) * i, sizeof(float));
    store_sum(targets[8], x_base + read_float(source + 8 * sizeof(float)));
    store_sum(targets[9], read_float(targets[1]) + read_float(targets[9]));
    const auto z_base = read_float(targets[2]);
    std::uint32_t scanned = 0;
    while (scanned < extent)
    {
        ++scanned; // LEA past the byte before the NUL test result is used
        if (name[scanned - 1] == '\0')
        {
            store_sum(targets[10], z_base + read_float(targets[10]));
            return scanned;
        }
    }
    return 0; // extent boundary: no Z store
}

extern "C" void sgn_cold_torque_40a160_port(std::uint32_t *out) noexcept
{
    double total = cold_zero;
    double step = cold_step;
    for (unsigned i = 0; i < 128; ++i)
    {
        out[i] = std::bit_cast<std::uint32_t>(static_cast<float>(std::sqrt(total)));
        total += step;
        if (i > 32)
        {
            if (i < 64)
            {
                step -= cold_step_decrement;
                if (step < cold_zero) // C0 set: negative step flips
                    step = cold_negative_step;
            }
            if (i > 76)
                step -= cold_late_decrement;
        }
    }
}

extern "C" void sgn_cold_turbo_40a71b_port(std::uint32_t *out) noexcept
{
    for (unsigned i = 0; i < 128; ++i)
        out[i] = std::bit_cast<std::uint32_t>(
            static_cast<float>(static_cast<double>(i) * cold_inverse128));
}

extern "C" void sgn_cold_launch_40a78b_port(const std::uint32_t *in,
                                            std::uint32_t *out) noexcept
{
    *out = std::bit_cast<std::uint32_t>(
        static_cast<float>(std::bit_cast<float>(*in) * cold_launch_scale));
}

extern "C" void sgn_cold_friction_40a82d_port(std::uint32_t *out) noexcept
{
    for (unsigned i = 0; i < 128; ++i)
        out[i] = (static_cast<double>(i) < cold_friction_limit) ? 0x3f800000u   // 1.0f
                                                                : 0x3ecccccdu; // 0.4f
}

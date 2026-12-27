// MASM x64 -> C port (PS Vita / ARM): source_modify_x64.asm — the modify-table
// DSL (16 expressions over three input dwords, pinned PE literals).
// Semantics: every op is a short x87 chain; x87 computes each step in the
// 80-bit stack and rounds ONCE at the final FSTP32. The C port mirrors that:
// all operands load exactly into double, the whole chain runs in double, and
// a single float cast at the end performs the only rounding. FSUBR mem =
// reverse subtract (mem - st0). Literals are pinned by hex bits (bit_cast) —
// batch-4/6 lesson: never hand-type decimal guesses (0x43a98000 is 339, not
// 320; 0x42fd70a5 is 126.72, not 0.1; 0x43330000 is 179, not 176).
#include <bit>
#include <cstdint>

namespace
{
constexpr float m_46e4f8 = std::bit_cast<float>(0x3c23d70au); // 0.01f
constexpr float m_46e49c = std::bit_cast<float>(0x41800000u); // 16.0f
constexpr float m_46ebe4 = std::bit_cast<float>(0x43a98000u); // 339.0f
constexpr float m_46e358 = std::bit_cast<float>(0x41a00000u); // 20.0f
constexpr float m_46e1f8 = std::bit_cast<float>(0x41000000u); // 8.0f
constexpr float m_46ebf0 = std::bit_cast<float>(0x42fd70a5u); // 126.72000885f
constexpr float m_46e1d4 = std::bit_cast<float>(0x43a00000u); // 320.0f
constexpr float m_46ebe8 = std::bit_cast<float>(0x43330000u); // 179.0f
constexpr float m_46e1d8 = std::bit_cast<float>(0x3f000000u); // 0.5f
} // namespace

extern "C" void sgn_modify_numeric_port(const std::uint32_t *in, std::uint32_t *dst,
                                        std::uint32_t expression) noexcept
{
    const double f0 = std::bit_cast<float>(in[0]);
    const double f1 = std::bit_cast<float>(in[1]);
    const double f2 = std::bit_cast<float>(in[2]);
    double out = 0.0;
    switch (expression)
    {
    case 0: // FILD in[0]
        out = static_cast<std::int32_t>(in[0]);
        break;
    case 1: // FILD in[0]; FMUL 0.01
        out = static_cast<std::int32_t>(in[0]) * static_cast<double>(m_46e4f8);
        break;
    case 2: // FILD in[0]; FMUL 16; FADD 339
        out = static_cast<std::int32_t>(in[0]) * static_cast<double>(m_46e49c) + m_46ebe4;
        break;
    case 3: // FMUL 20
        out = f0 * m_46e358;
        break;
    case 4: // FMUL 8
        out = f0 * m_46e1f8;
        break;
    case 5: // FMUL 126.72; FSUBR 320
        out = static_cast<double>(m_46e1d4) - f0 * m_46ebf0;
        break;
    case 6: // FILD in[0]; FSUBR f1; FMUL 126.72; FSUBR 179
        out = static_cast<double>(m_46ebe8) -
              (f1 - static_cast<std::int32_t>(in[0])) * m_46ebf0;
        break;
    case 7: // FILD in[0]; FSUBR f1; FADD f2; FMUL 126.72; FSUBR 320
        out = static_cast<double>(m_46e1d4) -
              (f1 - static_cast<std::int32_t>(in[0]) + f2) * m_46ebf0;
        break;
    case 8: // FADD f1
        out = f0 + f1;
        break;
    case 9: // FSUB f1
        out = f0 - f1;
        break;
    case 10: // FMUL f1
        out = f0 * f1;
        break;
    case 11: // FMUL f1; FADD f2
        out = f0 * f1 + f2;
        break;
    case 12: // FADD f1; FMUL 0.5
        out = (f0 + f1) * m_46e1d8;
        break;
    case 13: // f1 FMUL 0.5; FSUBR f0
        out = f0 - f1 * m_46e1d8;
        break;
    case 14: // f1 FADD f2; FMUL 0.5; FSUBR f0
        out = f0 - (f1 + f2) * m_46e1d8;
        break;
    default: // 15: f1 FADD f2; FSUBR f0
        out = f0 - (f1 + f2);
        break;
    }
    *dst = std::bit_cast<std::uint32_t>(static_cast<float>(out));
}

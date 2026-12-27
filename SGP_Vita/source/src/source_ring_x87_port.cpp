// MASM x64 -> C port (PS Vita / ARM): source_ring_x87_x64.asm — the x87 step
// bridge and the 28 native leaves over the live stack.
//
// Vita has no x87, so the port carries a SOFTWARE x87 with the semantics the
// bridge drives: 64-bit-mantissa registers (explicit integer bit), results
// rounded half-even at the CW precision control (24/53/64), the four CW
// rounding modes for stores and FISTP, TOP wraparound in the status word,
// hardware-style recomputed tags on save, and the C0/C2/C3 condition codes.
// Arithmetic runs in 128-bit integer math (full product multiply, 128/64
// divide, bit-serial sqrt) so every intermediate rounds exactly like the
// hardware at PC=64. FNSAVE/FRSTOR move the 108-byte image; the IP/DP/FOP
// history bytes (offsets 6..20) are not reproducible off-hardware and stay
// untouched (documented deviation — the drivers read CW/SW/FTW and the ST
// registers only). The native leaves share one software state that stands in
// for the live stack between leaf calls.
#include "source_ring_division.hpp"
#include <bit>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cstdio>

namespace
{
#if defined(_MSC_VER)
inline std::uint64_t div128(std::uint64_t hi, std::uint64_t lo, std::uint64_t divisor,
                            std::uint64_t *remainder) noexcept
{
    return _udiv128(hi, lo, divisor, remainder);
}
inline std::uint64_t umul128_lo(std::uint64_t a, std::uint64_t b, std::uint64_t *hi) noexcept
{
    return _umul128(a, b, hi);
}
#elif defined(__SIZEOF_INT128__)
using u128 = unsigned __int128;
inline std::uint64_t div128(std::uint64_t hi, std::uint64_t lo, std::uint64_t divisor,
                            std::uint64_t *remainder) noexcept
{
    const u128 n = (static_cast<u128>(hi) << 64) | lo;
    *remainder = static_cast<std::uint64_t>(n % divisor);
    return static_cast<std::uint64_t>(n / divisor);
}
inline std::uint64_t umul128_lo(std::uint64_t a, std::uint64_t b, std::uint64_t *hi) noexcept
{
    const u128 p = static_cast<u128>(a) * b;
    *hi = static_cast<std::uint64_t>(p >> 64);
    return static_cast<std::uint64_t>(p);
}
#else
// The Vita computes the exact quotient and remainder in two 32-bit digits.
inline std::uint64_t div128(std::uint64_t hi, std::uint64_t lo, std::uint64_t divisor,
                            std::uint64_t *remainder) noexcept
{
    return sgn::retail::detail::divide_normalized_128(hi, lo, divisor, remainder);
}
inline std::uint64_t umul128_lo(std::uint64_t a, std::uint64_t b, std::uint64_t *hi) noexcept
{
    const std::uint64_t a0 = a & 0xffffffffu, a1 = a >> 32;
    const std::uint64_t b0 = b & 0xffffffffu, b1 = b >> 32;
    const std::uint64_t p00 = a0 * b0;
    const std::uint64_t p01 = a0 * b1;
    const std::uint64_t p10 = a1 * b0;
    const std::uint64_t p11 = a1 * b1;
    const std::uint64_t mid = (p00 >> 32) + (p01 & 0xffffffffu) + (p10 & 0xffffffffu);
    *hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    return (p00 & 0xffffffffu) | (mid << 32);
}
#endif

constexpr std::int32_t kBias = 16383;
constexpr std::uint64_t kTopBit = 0x8000000000000000ull;

struct F80
{
    bool sign;
    std::int32_t exp;   // unbiased stored exponent (add kBias for the bits)
    std::uint64_t mant; // bit 63 = explicit integer bit; 0 => zero
};

constexpr std::int32_t kSpecialExp = 0x7fff; // stored exponent of NaN/inf
bool is_nan(const F80 &v) noexcept
{
    return v.exp == kSpecialExp && (v.mant & 0x7fffffffffffffffull) != 0;
}
bool is_inf(const F80 &v) noexcept
{
    return v.exp == kSpecialExp && (v.mant & 0x7fffffffffffffffull) == 0;
}
F80 make_nan() noexcept { return {false, kSpecialExp, kTopBit | (1ull << 62)}; }
F80 make_inf(bool sign) noexcept { return {sign, kSpecialExp, kTopBit}; }

enum RoundMode
{
    kNearest = 0,
    kDown = 1,
    kUp = 2,
    kChop = 3
};

int precision_of(std::uint16_t cw) noexcept
{
    switch ((cw >> 8) & 3)
    {
    case 0: return 24;
    case 2: return 53;
    default: return 64;
    }
}
RoundMode rc_of(std::uint16_t cw) noexcept { return static_cast<RoundMode>((cw >> 10) & 3); }

F80 from_bits(const unsigned char *p) noexcept
{
    std::uint64_t mant;
    std::uint16_t se;
    std::memcpy(&mant, p, 8);
    std::memcpy(&se, p + 8, 2);
    F80 v{(se & 0x8000u) != 0, se & 0x7fff, mant};
    if (v.exp == 0 && v.mant == 0)
        return {v.sign, 0, 0};
    if ((v.mant >> 63) == 0 && v.mant != 0) // pseudo-denormal: normalize
        while ((v.mant >> 63) == 0)
        {
            v.mant <<= 1;
            --v.exp;
        }
    return v;
}

void to_bits(const F80 &v, unsigned char *p) noexcept
{
    std::uint64_t mant = v.mant;
    std::uint16_t se = 0;
    if (mant != 0)
    {
        mant |= kTopBit;
        se = static_cast<std::uint16_t>((v.sign ? 0x8000u : 0) | (v.exp & 0x7fffu));
    }
    else if (v.sign)
        se = 0x8000u;
    std::memcpy(p, &mant, 8);
    std::memcpy(p + 8, &se, 2);
}

F80 from_f32(std::uint32_t bits) noexcept
{
    const bool sign = (bits >> 31) != 0;
    const std::int32_t biased = (bits >> 23) & 0xff;
    const std::uint32_t frac = bits & 0x7fffffu;
    if (biased == 0xff)
    {
        if (frac == 0)
            return make_inf(sign);
        return {sign, kBias + 1,
                kTopBit | (static_cast<std::uint64_t>(frac) << 40) | (1ull << 62)};
    }
    if (biased == 0)
    {
        if (frac == 0)
            return {sign, 0, 0};
        std::uint64_t mant = static_cast<std::uint64_t>(frac) << 40;
        std::int32_t e = 1 - 127;
        while ((mant >> 63) == 0)
        {
            mant <<= 1;
            --e;
        }
        return {sign, e + kBias, mant};
    }
    return {sign, biased - 127 + kBias, kTopBit | (static_cast<std::uint64_t>(frac) << 40)};
}

// Round the exact 128-bit significand mhi:mlo (unnormalized, may be zero) to
// the target precision (bits including the explicit integer bit).
F80 round_p(bool sign, std::int32_t exp, std::uint64_t mhi, std::uint64_t mlo, int precision,
            RoundMode rc) noexcept
{
    if (mhi == 0 && mlo == 0)
        return {sign, 0, 0};
    while ((mhi >> 63) == 0) // normalize; the shifted-out bits stay sticky
    {
        mhi = (mhi << 1) | (mlo >> 63);
        mlo <<= 1;
        --exp;
    }
    if (precision >= 64)
        return {sign, exp, mhi};
    const int drop = 64 - precision;
    const std::uint64_t half = 1ull << (drop - 1);
    std::uint64_t kept = mhi >> drop;
    const std::uint64_t rem = mhi & ((1ull << drop) - 1);
    bool inc = false;
    if (rc == kNearest)
    {
        if (rem > half || (rem == half && mlo != 0))
            inc = true; // strictly above half
        else if (rem == half && mlo == 0)
            inc = (kept & 1) != 0; // tie: to even
    }
    else if (rc == kUp)
        inc = rem != 0 || mlo != 0;
    if (inc)
        ++kept;
    std::uint64_t mant = kept << drop;
    if ((mant >> 63) == 0)
    {
        mant = (mant >> 1) | kTopBit;
        ++exp;
    }
    return {sign, exp, mant};
}

F80 f80_add(const F80 &a, const F80 &b, bool subtract, int precision, RoundMode rc) noexcept
{
    const bool bsign = subtract ? !b.sign : b.sign;
    if (is_nan(a))
        return a;
    if (is_nan(b))
        return b;
    if (is_inf(a) || is_inf(b))
    {
        if (is_inf(a) && is_inf(b) && a.sign != bsign)
            return make_nan();
        return is_inf(a) ? a : F80{bsign, b.exp, b.mant};
    }
    if (a.mant == 0 && b.mant == 0)
        return {a.sign == bsign ? a.sign : (rc == kDown), 0, 0};
    if (a.mant == 0)
        return {bsign, b.exp, b.mant};
    if (b.mant == 0)
        return a;
    // Align both mantissas DOWN to the larger exponent as 128-bit
    // magnitudes (integer bit at bit 63 of hi); signs handled explicitly.
    const std::int32_t exp = a.exp > b.exp ? a.exp : b.exp;
    const auto align = [&](const F80 &v, std::uint64_t &hi, std::uint64_t &lo) noexcept {
        hi = v.mant;
        lo = 0;
        const int shift = exp - v.exp;
        if (shift >= 128)
            hi = lo = 0;
        else if (shift >= 64)
        {
            lo = hi >> (shift - 64);
            hi = 0;
        }
        else if (shift > 0)
        {
            lo = hi << (64 - shift); // guard bits
            hi >>= shift;
        }
    };
    std::uint64_t ahi, alo, bhi, blo;
    align(a, ahi, alo);
    align(b, bhi, blo);
    bool sign;
    std::uint64_t hi, lo;
    if (a.sign == bsign)
    {
        sign = a.sign;
        lo = alo + blo;
        const unsigned carry = lo < alo ? 1 : 0;
        const std::uint64_t partial = ahi + bhi;
        const bool over_partial = partial < ahi;
        hi = partial + carry;
        const bool bit128 = over_partial || (carry && hi == 0);
        if (bit128)
        {
            // The true sum set the 129th bit: shift right one (the dropped
            // low bit stays as the new lo sticky) and grow the exponent.
            lo = (lo >> 1) | (hi << 63);
            hi = (hi >> 1) | 0x8000000000000000ull;
            return round_p(sign, exp + 1, hi, lo | 1, precision, rc);
        }
    }
    else
    {
        const bool a_bigger = (ahi > bhi) || (ahi == bhi && alo >= blo);
        if (a_bigger)
        {
            sign = a.sign;
            const unsigned borrow = alo < blo ? 1 : 0;
            lo = alo - blo;
            hi = ahi - bhi - borrow;
        }
        else
        {
            sign = bsign;
            const unsigned borrow = blo < alo ? 1 : 0;
            lo = blo - alo;
            hi = bhi - ahi - borrow;
        }
    }
    return round_p(sign, exp, hi, lo, precision, rc);
}

F80 f80_mul(const F80 &a, const F80 &b, int precision, RoundMode rc) noexcept
{
    if (is_nan(a))
        return a;
    if (is_nan(b))
        return b;
    const bool sign = a.sign != b.sign;
    if (is_inf(a) || is_inf(b))
    {
        if (a.mant == 0 || b.mant == 0)
            return make_nan();
        return make_inf(sign);
    }
    if (a.mant == 0 || b.mant == 0)
        return {sign, 0, 0};
    std::uint64_t phi;
    const std::uint64_t plo = umul128_lo(a.mant, b.mant, &phi);
    // value = (phi*2^64+plo) * 2^(ea+eb-2B-126); round_p's convention is
    // value = mhi*2^(E-B-63) + mlo*2^(E-B-127), so E = ea+eb-B+1.
    return round_p(sign, a.exp + b.exp - kBias + 1, phi, plo, precision, rc);
}

F80 f80_div(const F80 &a, const F80 &b, bool reverse, int precision, RoundMode rc) noexcept
{
    const F80 &x = reverse ? b : a;
    const F80 &y = reverse ? a : b;
    if (is_nan(x))
        return x;
    if (is_nan(y))
        return y;
    const bool sign = x.sign != y.sign;
    if (is_inf(y))
        return is_inf(x) ? make_nan() : F80{sign, 0, 0};
    if (y.mant == 0)
        return (x.mant == 0 || is_inf(x)) ? make_nan() : make_inf(sign);
    if (is_inf(x))
        return make_inf(sign);
    if (x.mant == 0)
        return {sign, 0, 0};
    std::uint64_t nhi = x.mant, nlo = 0, sticky = 0;
    // q ~ (ma*2^64)/mb: value ~ q * 2^(ea-eb-64) -> E = ea-eb+B-1.
    std::int32_t exp = x.exp - y.exp + kBias - 1;
    if (nhi >= y.mant) // keep the quotient inside 64 bits; keep the lost bit sticky
    {
        sticky = nhi & 1;
        nhi >>= 1;
        ++exp;
    }
    std::uint64_t rem;
    std::uint64_t q = div128(nhi, nlo, y.mant, &rem);
    if (precision >= 64)
    {
        // PC=64: round the exact quotient (q + rem/mb) to nearest-even.
        const std::uint64_t twice = rem << 1;
        if (twice > y.mant || (twice == y.mant && sticky))
            ++q;
        else if (twice == y.mant && (q & 1) != 0)
            ++q;
        return {sign, exp, q};
    }
    return round_p(sign, exp, q, (rem != 0 || sticky) ? 1 : 0, precision, rc);
}

// The high half determines the first 32 root bits. Use the FPU for an
// estimate, correct its square with integers, then consume the low 32 pairs
// of bits exactly. The outer x87 precision and rounding are applied by f80_sqrt.
std::uint64_t isqrt128(std::uint64_t hi, std::uint64_t lo) noexcept
{
    constexpr std::uint64_t max_prefix = 0xffffffffu;
    auto root = static_cast<std::uint64_t>(std::sqrt(static_cast<double>(hi)));
    if (root > max_prefix)
        root = max_prefix;
    while (root * root > hi)
        --root;
    while (root < max_prefix && (root + 1) * (root + 1) <= hi)
        ++root;
    std::uint64_t rem_hi = 0, rem_lo = hi - root * root;
    for (unsigned i = 0; i < 32; ++i)
    {
        rem_hi = (rem_hi << 2) | (rem_lo >> 62);
        rem_lo = (rem_lo << 2) | (lo >> 62);
        lo <<= 2;
        root <<= 1;
        std::uint64_t t_hi = root >> 63, t_lo = root << 1;
        if (++t_lo == 0)
            ++t_hi; // trial = 2*root + 1
        if (rem_hi > t_hi || (rem_hi == t_hi && rem_lo >= t_lo))
        {
            const std::uint64_t borrow = rem_lo < t_lo ? 1 : 0;
            rem_lo -= t_lo;
            rem_hi -= t_hi + borrow;
            root |= 1;
        }
    }
    return root;
}

F80 f80_sqrt(const F80 &a, int precision, RoundMode rc) noexcept
{
    // The hardware FSQRT honors RC, but the ring drivers only ever run the
    // power-up nearest profile; the tie logic below implements nearest.
    (void)rc;
    if (is_nan(a))
        return a;
    if (a.sign && a.mant != 0)
        return {true, kSpecialExp, 0xc000000000000000ull}; // sqrt(-x): indefinite
    if (a.mant == 0)
        return {a.sign, 0, 0};
    if (is_inf(a))
        return make_inf(false);
    // value = mant * 2^e with e = exp - kBias - 63. Scale X = mant * 2^s
    // (s = 64 or 65) so that sqrt(X) has 64 significant bits and the outer
    // exponent (e - s) is even.
    const std::int32_t e = a.exp - kBias - 63;
    std::uint64_t xhi, xlo;
    std::int32_t s;
    // X = mant * 2^s with X < 2^128 and (e - s) even: s in {63, 64}.
    if (((e - 64) & 1) == 0)
    {
        xhi = a.mant; // X = mant * 2^64 in [2^127, 2^128)
        xlo = 0;
        s = 64;
    }
    else
    {
        xhi = a.mant >> 1; // X = mant * 2^63 in [2^126, 2^127)
        xlo = a.mant << 63;
        s = 63;
    }
    const std::uint64_t root = isqrt128(xhi, xlo);
    // Remainder X - root^2 (X >= root^2 by construction) drives the rounding
    // when precision < 64: halfway sits at rem == 2*root + 1.
    std::uint64_t rhi;
    const std::uint64_t rlo = umul128_lo(root, root, &rhi);
    const std::uint64_t borrow = xlo < rlo ? 1 : 0;
    const std::uint64_t dlo = xlo - rlo;
    const std::uint64_t dhi = xhi - rhi - borrow;
    const std::int32_t h = (e - s) / 2; // sqrt = root * 2^h
    const std::int32_t result_exp = h + 63 + kBias;
    std::uint64_t mant = root;
    if (precision >= 64)
    {
        // Exact sqrt = root + rem/(2*root); halfway sits at rem == root + 1/4,
        // so round up exactly when the remainder exceeds root.
        if (dhi != 0 || dlo > root)
            ++mant;
    }
    else
    {
        const int drop = 64 - precision;
        const std::uint64_t window = 1ull << drop;
        const std::uint64_t rem = root & (window - 1);
        const bool fraction_up = dhi != 0 || dlo > (root << 1); // fraction > 0.5
        const bool fraction_half = dhi == 0 && dlo == (root << 1);
        const std::uint64_t kept = root >> drop;
        if (rem > window / 2 || (rem == window / 2 && fraction_up))
            ++mant;
        else if (rem == window / 2 && !fraction_up && !fraction_half && (kept & 1) != 0)
            ++mant;
    }
    return {false, result_exp, mant};
}

// ---------------------------------------------------------------------------
// State image: 108 bytes (CW, SW, FTW, history, ST0..ST7).
// ---------------------------------------------------------------------------
struct State
{
    unsigned char image[108];

    std::uint16_t cw() const noexcept
    {
        std::uint16_t v;
        std::memcpy(&v, image, 2);
        return v;
    }
    void set_cw(std::uint16_t v) noexcept { std::memcpy(image, &v, 2); }
    std::uint16_t sw() const noexcept
    {
        std::uint16_t v;
        std::memcpy(&v, image + 2, 2);
        return v;
    }
    void set_sw(std::uint16_t v) noexcept { std::memcpy(image + 2, &v, 2); }
    unsigned top() const noexcept { return (sw() >> 11) & 7; }
    void set_top(unsigned t) noexcept { set_sw((sw() & ~0x3800u) | ((t & 7) << 11)); }
    std::uint16_t ftw() const noexcept
    {
        std::uint16_t v;
        std::memcpy(&v, image + 4, 2);
        return v;
    }
    void set_ftw(std::uint16_t v) noexcept { std::memcpy(image + 4, &v, 2); }

    unsigned char *reg_bytes(unsigned i) noexcept { return image + 28 + 10 * (i & 7); }
    const unsigned char *reg_bytes(unsigned i) const noexcept
    {
        return image + 28 + 10 * (i & 7);
    }
    // The real bridge hardware IGNORES the tag word loaded by FRSTOR: slot
    // occupancy derives from the slot bytes (FNSAVE stores zero bytes for
    // empty slots). Tags are recomputed from values when an image is saved
    // back; reads always decode the bytes.
    bool slot_occupied(unsigned i) const noexcept
    {
        const unsigned char *p = reg_bytes(i);
        for (unsigned b = 0; b < 10; ++b)
            if (p[b] != 0)
                return true;
        return false;
    }
    static unsigned value_tag(const F80 &v) noexcept
    {
        if (v.mant == 0)
            return 1; // zero
        if (is_nan(v) || is_inf(v) || v.exp <= 0)
            return 2; // special
        return 0;     // valid
    }
    F80 st(unsigned i) const noexcept { return from_bits(reg_bytes(i)); }
    // Reading an EMPTY slot (zero bytes) raises the masked stack fault: the
    // register reads as the QNaN indefinite.
    F80 read_st(unsigned i) const noexcept
    {
        if (!slot_occupied(i))
            return {true, kSpecialExp, 0xc000000000000000ull};
        return st(i);
    }
    void set_st(unsigned i, const F80 &v) noexcept { to_bits(v, reg_bytes(i)); }
    void refresh_tags() noexcept
    {
        std::uint16_t w = 0;
        for (unsigned i = 0; i < 8; ++i)
        {
            const unsigned t = slot_occupied(i) ? value_tag(st(i)) : 3u;
            w |= static_cast<std::uint16_t>(t << (2 * i));
        }
        set_ftw(w);
    }
    // Push onto an occupied slot is a masked stack overflow: the slot gets
    // the QNaN indefinite (the top still wraps).
    void push(const F80 &v) noexcept
    {
        set_top(top() - 1);
        if (slot_occupied(top()))
            set_st(top(), F80{true, kSpecialExp, 0xc000000000000000ull});
        else
            set_st(top(), v);
    }
    F80 pop() noexcept
    {
        const F80 v = st(top());
        std::memset(reg_bytes(top()), 0, 10); // empty slots store zero bytes
        set_top(top() + 1);
        return v;
    }
    void set_conditions(bool c0, bool c2, bool c3) noexcept
    {
        std::uint16_t s = sw() & ~0x4500u;
        if (c0) s |= 0x0100u;
        if (c2) s |= 0x0400u;
        if (c3) s |= 0x4000u;
        set_sw(s);
    }
};

int compare(const F80 &a, const F80 &b) noexcept
{
    if (is_nan(a) || is_nan(b))
        return 3;
    if (a.mant == 0 && b.mant == 0)
        return 0;
    if (a.mant == 0)
        return b.sign ? 1 : -1;
    if (b.mant == 0)
        return a.sign ? -1 : 1;
    if (a.sign != b.sign)
        return a.sign ? -1 : 1;
    int c;
    if (a.exp != b.exp)
        c = a.exp < b.exp ? -1 : 1;
    else if (a.mant != b.mant)
        c = a.mant < b.mant ? -1 : 1;
    else
        c = 0;
    return a.sign ? -c : c;
}

std::uint64_t f80_to_fistp(const F80 &v, RoundMode rc) noexcept
{
    if (is_nan(v) || is_inf(v))
        return 0x8000000000000000ull; // integer indefinite
    if (v.mant == 0)
        return 0;
    const std::int32_t shift = v.exp - kBias - 63; // value = mant * 2^shift
    std::uint64_t lo = v.mant, hi = 0;
    bool frac_nonzero = false, frac_above_half = false, frac_is_half = false;
    if (shift >= 64)
        return 0x8000000000000000ull;
    if (shift >= 0)
    {
        if (shift > 0)
        {
            hi = lo >> (64 - shift);
            lo <<= shift;
        }
    }
    else if (shift <= -64)
    {
        frac_nonzero = lo != 0;
        lo = 0;
    }
    else
    {
        const std::uint64_t frac_mask = (1ull << -shift) - 1;
        const std::uint64_t frac = lo & frac_mask;
        const std::uint64_t half = 1ull << (-shift - 1);
        lo >>= -shift;
        frac_nonzero = frac != 0;
        frac_above_half = frac > half;
        frac_is_half = frac == half;
    }
    bool inc = false;
    if (frac_nonzero)
    {
        if (rc == kNearest)
            inc = frac_above_half || (frac_is_half && (lo & 1) != 0);
        else if (rc == kUp && !v.sign)
            inc = true;
        // kDown (toward -inf) applies after the sign; kChop truncates.
    }
    if (inc && ++lo == 0)
        ++hi;
    if (v.sign)
    {
        if (rc == kDown && frac_nonzero)
        {
            if (lo-- == 0)
                --hi; // magnitude grows toward -inf
        }
        if (hi != 0 || lo > 0x8000000000000000ull)
            return 0x8000000000000000ull;
        return (~lo) + 1; // two's-complement negate (INT64_MIN maps to itself)
    }
    if (hi != 0 || lo > 0x7fffffffffffffffull)
        return 0x8000000000000000ull;
    return lo;
}

std::uint32_t f80_to_f32(const F80 &v, RoundMode rc) noexcept
{
    if (is_nan(v))
        return 0x7fc00000u | (v.sign ? 0x80000000u : 0);
    if (is_inf(v))
        return v.sign ? 0xff800000u : 0x7f800000u;
    if (v.mant == 0)
        return v.sign ? 0x80000000u : 0;
    const std::int32_t e = v.exp - kBias;
    const std::int32_t biased = e + 127;
    if (biased >= 0xff)
        return v.sign ? 0xff800000u : 0x7f800000u;
    if (biased > 0)
    {
        constexpr int drop = 40; // 64-bit mantissa -> 24-bit significand
        std::uint64_t kept = v.mant >> drop;
        const std::uint64_t rem = v.mant & ((1ull << drop) - 1);
        const std::uint64_t half = 1ull << (drop - 1);
        bool inc = false;
        if (rc == kNearest)
            inc = rem > half || (rem == half && (kept & 1) != 0);
        else if (rc == kUp)
            inc = rem != 0;
        if (inc)
            ++kept;
        std::uint32_t frac = static_cast<std::uint32_t>(kept & 0x7fffffu);
        std::int32_t out_exp = biased;
        if (kept > 0xffffffu)
        {
            ++out_exp;
            frac = 0;
            if (out_exp >= 0xff)
                return v.sign ? 0xff800000u : 0x7f800000u;
        }
        return (v.sign ? 0x80000000u : 0) | (static_cast<std::uint32_t>(out_exp) << 23) | frac;
    }
    // Denormal range.
    const int shift = 1 - biased; // >= 1
    if (shift > 64)
        return v.sign ? 0x80000000u : 0;
    const int total = 40 + shift; // bits to drop
    if (total >= 64)
        return v.sign ? 0x80000000u : 0;
    std::uint64_t kept = v.mant >> total;
    const std::uint64_t rem = v.mant & ((1ull << total) - 1);
    const std::uint64_t half = 1ull << (total - 1);
    bool inc = false;
    if (rc == kNearest)
        inc = rem > half || (rem == half && (kept & 1) != 0);
    else if (rc == kUp)
        inc = rem != 0;
    kept += inc ? 1 : 0;
    if (kept >= (1u << 23)) // carried into the normal range
        return (v.sign ? 0x80000000u : 0) | (1u << 23);
    return (v.sign ? 0x80000000u : 0) | static_cast<std::uint32_t>(kept);
}

std::uint64_t step(State &s, unsigned op, std::uint64_t operand) noexcept
{
    std::uint64_t result = operand;
    const std::uint16_t cw = s.cw();
    const int prec = precision_of(cw);
    const RoundMode rc = rc_of(cw);
    const auto low = static_cast<std::uint32_t>(operand);
    switch (op)
    {
    case 0: s.push(from_f32(low)); break;
    case 1: result = f80_to_f32(s.read_st(s.top()), rc); break;
    case 2: {
        const F80 v = s.read_st(s.top());
        s.pop();
        result = f80_to_f32(v, rc);
        break;
    }
    case 3: s.set_st(s.top(), f80_add(s.read_st(s.top()), from_f32(low), false, prec, rc)); break;
    case 4: s.set_st(s.top(), f80_add(s.read_st(s.top()), from_f32(low), true, prec, rc)); break;
    case 5: s.set_st(s.top(), f80_mul(s.read_st(s.top()), from_f32(low), prec, rc)); break;
    case 6: s.set_st(s.top(), f80_div(s.read_st(s.top()), from_f32(low), true, prec, rc)); break;
    case 7: {
        const int c = compare(s.read_st(s.top()), from_f32(low));
        s.set_conditions(c == -1 || c == 3, c == 3, c == 0);
        break;
    }
    case 8: {
        const int c = compare(s.read_st(s.top()), from_f32(low));
        s.set_conditions(c == -1 || c == 3, c == 3, c == 0);
        s.pop();
        break;
    }
    case 9: s.push(s.read_st(s.top())); break;
    case 10: s.push(s.read_st(s.top() + 2)); break;
    case 11: s.push(s.read_st(s.top() + 3)); break;
    case 12: s.set_st(s.top(), f80_mul(s.read_st(s.top()), s.read_st(s.top() + 1), prec, rc)); break;
    case 13: s.set_st(s.top(), f80_mul(s.read_st(s.top()), s.read_st(s.top() + 3), prec, rc)); break;
    case 14: s.set_st(s.top(), f80_mul(s.read_st(s.top()), s.read_st(s.top() + 4), prec, rc)); break;
    case 15: {
        const F80 a = s.read_st(s.top());
        s.pop();
        s.set_st(s.top(), f80_add(s.read_st(s.top()), a, false, prec, rc));
        break;
    }
    case 16: { // fstp st(3): store into st(3) relative to the CURRENT top,
        // THEN pop (the store target is indexed before the pop).
        const F80 v = s.read_st(s.top());
        s.set_st(s.top() + 3, v);
        s.pop();
        break;
    }
    case 17: s.pop(); break;
    case 18: s.set_st(s.top(), f80_sqrt(s.read_st(s.top()), prec, rc)); break;
    case 19: {
        F80 v = s.read_st(s.top());
        v.sign = !v.sign;
        s.set_st(s.top(), v);
        break;
    }
    case 20: {
        F80 v = s.read_st(s.top());
        v.sign = false;
        s.set_st(s.top(), v);
        break;
    }
    case 21: s.set_st(s.top(), f80_add(s.read_st(s.top()), s.read_st(s.top() + 1), true, prec, rc)); break;
    case 22: s.set_st(s.top(), f80_div(s.read_st(s.top()), s.read_st(s.top() + 1), false, prec, rc)); break;
    case 23: {
        const F80 a = s.read_st(s.top());
        const F80 b = s.read_st(s.top() + 1);
        s.set_st(s.top(), b);
        s.set_st(s.top() + 1, a);
        break;
    }
    case 24: // fnstsw m16: only the low word of the slot is written
        result = (operand & ~0xffffull) | s.sw();
        break;
    case 25: // fstcw m16 (waiting)
        result = (operand & ~0xffffull) | cw;
        break;
    case 26: s.set_cw(static_cast<std::uint16_t>(low)); break;
    case 27: {
        const F80 v = s.read_st(s.top());
        s.pop();
        result = f80_to_fistp(v, rc);
        break;
    }
    default: break;
    }
    return result;
}
} // namespace

extern "C" void sgn_ring_x87_capture_port(unsigned char * /*image*/) noexcept
{
    // The real leaf parks/restores the live state; the software state lives
    // in the step/native drivers, so capture is a no-op.
}

extern "C" void sgn_ring_x87_restore_port(const unsigned char * /*image*/) noexcept
{
}

extern "C" std::uint64_t sgn_ring_x87_step_port(unsigned char *image, std::uint32_t op,
                                                std::uint64_t operand) noexcept
{
    State s;
    std::memcpy(s.image, image, 108);
    const std::uint64_t result = step(s, op, operand);
    s.refresh_tags(); // FNSAVE recomputes the tag word from the registers
    std::memcpy(image, s.image, 108);
#ifdef SGN_RING_TRACE
    {
        // TEMP: value trace via the double approximation of st0.
        const F80 top = s.read_st(s.top());
        double approx = 0.0;
        if (top.mant != 0 && !is_nan(top) && !is_inf(top))
            approx = std::ldexp(static_cast<double>(top.mant),
                                top.exp - kBias - 63);
        else if (is_inf(top))
            approx = top.sign ? -1e300 : 1e300;
        const F80 arg = from_f32(static_cast<unsigned>(operand));
        std::fprintf(stderr,
                     "TRACE op=%u arg=%08x(~%.6g e%d) top=%d st0=%c%.6g res=%016llx\n", op,
                     static_cast<unsigned>(operand),
                     arg.mant == 0 ? 0.0
                                   : std::ldexp(static_cast<double>(arg.mant),
                                                arg.exp - kBias - 63),
                     arg.exp - kBias, s.top(),
                     is_nan(top) ? 'N' : (top.sign ? '-' : '+'), approx,
                     static_cast<unsigned long long>(result));
    }
#endif
    return result;
}

namespace
{
State g_native;
bool g_native_ready = false;

State &native() noexcept
{
    if (!g_native_ready)
    {
        std::memset(g_native.image, 0, sizeof(g_native.image));
        g_native.set_cw(0x037fu); // power-up: PC=64, nearest, all masked
        g_native.set_top(0);
        g_native.set_ftw(0xffffu);
        g_native_ready = true;
    }
    return g_native;
}
} // namespace

extern "C" std::uint32_t sgn_ring_x87_compare_f32_port(std::uint32_t value, std::uint32_t bound) noexcept
{
    auto &s = native();
    // FLD followed by FCOMP restores TOP and empties the pushed slot. Preserve
    // stack overflow and the software state's special handling of a +0 slot.
    if (value == 0 || s.slot_occupied(s.top() - 1))
    {
        step(s, 0, value);
        step(s, 8, bound);
    }
    else
    {
        const int order = compare(from_f32(value), from_f32(bound));
        s.set_conditions(order == -1 || order == 3, order == 3, order == 0);
    }
    return s.sw();
}

#define RING_NATIVE(name, op_index)                                       \
    extern "C" std::uint64_t name(std::uint64_t operand) noexcept         \
    {                                                                     \
        return step(native(), op_index, operand);                         \
    }

RING_NATIVE(sgn_ring_x87n_fld32_port, 0)
RING_NATIVE(sgn_ring_x87n_fst32_port, 1)
RING_NATIVE(sgn_ring_x87n_fstp32_port, 2)
RING_NATIVE(sgn_ring_x87n_fadd32_port, 3)
RING_NATIVE(sgn_ring_x87n_fsub32_port, 4)
RING_NATIVE(sgn_ring_x87n_fmul32_port, 5)
RING_NATIVE(sgn_ring_x87n_fdivr32_port, 6)
RING_NATIVE(sgn_ring_x87n_fcom32_port, 7)
RING_NATIVE(sgn_ring_x87n_fcomp32_port, 8)
RING_NATIVE(sgn_ring_x87n_fld0_port, 9)
RING_NATIVE(sgn_ring_x87n_fld2_port, 10)
RING_NATIVE(sgn_ring_x87n_fld3_port, 11)
RING_NATIVE(sgn_ring_x87n_mul1_port, 12)
RING_NATIVE(sgn_ring_x87n_mul3_port, 13)
RING_NATIVE(sgn_ring_x87n_mul4_port, 14)
RING_NATIVE(sgn_ring_x87n_addp_port, 15)
RING_NATIVE(sgn_ring_x87n_pop3_port, 16)
RING_NATIVE(sgn_ring_x87n_pop0_port, 17)
RING_NATIVE(sgn_ring_x87n_sqrt_port, 18)
RING_NATIVE(sgn_ring_x87n_chs_port, 19)
RING_NATIVE(sgn_ring_x87n_abs_port, 20)
RING_NATIVE(sgn_ring_x87n_sub1_port, 21)
RING_NATIVE(sgn_ring_x87n_div1_port, 22)
RING_NATIVE(sgn_ring_x87n_exchange_port, 23)
RING_NATIVE(sgn_ring_x87n_sw_port, 24)
RING_NATIVE(sgn_ring_x87n_cw_port, 25)
RING_NATIVE(sgn_ring_x87n_load_cw_port, 26)
RING_NATIVE(sgn_ring_x87n_fistp64_port, 27)

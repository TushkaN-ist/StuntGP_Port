// MASM x64 -> C port (PS Vita / ARM): source_native_crt_fpu_x64.asm — the CRT
// FPU self-probe pair of the original runtime.
//
// sgn_crt_probe_464188: the classic precision probe n=4195835.0, d=3145727.0
// (Kahan/paranoid lineage). x87 semantics: FDIV rounds the quotient to the
// active mantissa (64-bit at power-up PC=64), FMUL rounds the product back,
// FSUBR is exact (Sterbenz), the residual is stored as float64 and compared
// with 0.0; the leaf returns 1 iff the residual is strictly positive.
// Exact-rational evaluation of that sequence (round-to-nearest-even at the
// mantissa width, verified for 24/53/64 bits) gives quotient*d rounding back
// to EXACTLY n at every width, i.e. residual == +0.0 on every conforming FPU:
// the function is a constant 0. (A nonzero residual would only appear on the
// broken-FDIV hardware the probe was written to detect.) The desktop oracle
// runs the real x87 leaf against this port at both PC=64 and PC=53.
//
// sgn_crt_precision_464176: FLDCW with PC=53 (and FNCLEx). On ARM/VFP there is
// no x87 control word: float32/float64 arithmetic is the only mode, and the
// port baseline (whole chains in double, one final float rounding) already
// matches PC=53 semantics — the port is a documented no-op. (The MSVC x64
// _controlfp_s wrapper REJECTS _MCW_PC — precision control is unsupported
// there — so no desktop mirror is possible; the asm leaf remains the state
// authority in oracle runs.)
#include <cstdint>

extern "C" std::uint32_t sgn_crt_probe_464188_port() noexcept
{
    return 0; // residual == +0.0 on all conforming FPUs; see header comment.
}

extern "C" void sgn_crt_precision_464176_port() noexcept
{
}

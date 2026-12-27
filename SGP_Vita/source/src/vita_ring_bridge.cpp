// NEW HOST (Vita): forwarding bridges from the recovered asm entry spellings
// to the byte-verified C ports. source_race_ring_render.cpp and the RingX87
// header name the x64 MASM symbols; the Vita build links the port bodies
// (source_race_ring_render_port.cpp, source_ring_x87_port.cpp) under these
// exact names, so the glue translations stay untouched. Pointer parameters
// forward verbatim: the ports reinterpret the same source layouts.
#include <cstdint>

// ---- ring render (source_race_ring_render_port.cpp) ----
extern "C" std::uint32_t sgn_source_ring_nonzero_41f313_port(const std::uint32_t *) noexcept;
extern "C" std::uint32_t sgn_source_ring_depth_41ee19_port(const std::uint32_t *) noexcept;
extern "C" void sgn_source_ring_mul_float_port(const std::uint32_t *, const std::uint32_t *,
                                               std::uint32_t *) noexcept;
extern "C" std::uint32_t sgn_source_ring_mul_integer_port(const std::uint32_t *, const std::uint32_t *) noexcept;
extern "C" std::uint32_t sgn_source_ring_uint_alpha_port(const std::uint32_t *, const std::uint32_t *) noexcept;
extern "C" void sgn_source_ring_world_point_41e792_port(const std::uint64_t *, void *) noexcept;
extern "C" void sgn_source_ring_screen_head_41ee41_port(const std::uint64_t *) noexcept;

extern "C" std::uint32_t sgn_source_ring_nonzero_41f313(const float *in) noexcept
{
    return sgn_source_ring_nonzero_41f313_port(reinterpret_cast<const std::uint32_t *>(in));
}
extern "C" std::uint32_t sgn_source_ring_depth_41ee19(const void *in) noexcept
{
    return sgn_source_ring_depth_41ee19_port(reinterpret_cast<const std::uint32_t *>(in));
}
extern "C" void sgn_source_ring_mul_float(const float *a, const float *b, float *out) noexcept
{
    sgn_source_ring_mul_float_port(reinterpret_cast<const std::uint32_t *>(a),
                                   reinterpret_cast<const std::uint32_t *>(b),
                                   reinterpret_cast<std::uint32_t *>(out));
}
extern "C" std::uint32_t sgn_source_ring_mul_integer(const float *a, const float *b) noexcept
{
    return sgn_source_ring_mul_integer_port(reinterpret_cast<const std::uint32_t *>(a),
                                            reinterpret_cast<const std::uint32_t *>(b));
}
extern "C" std::uint32_t sgn_source_ring_uint_alpha(const std::uint32_t *a, const float *b) noexcept
{
    return sgn_source_ring_uint_alpha_port(a, reinterpret_cast<const std::uint32_t *>(b));
}
extern "C" void sgn_source_ring_world_point_41e792(const void *inputs, void *output) noexcept
{
    sgn_source_ring_world_point_41e792_port(static_cast<const std::uint64_t *>(inputs), output);
}
extern "C" void sgn_source_ring_screen_head_41ee41(const void *inputs) noexcept
{
    sgn_source_ring_screen_head_41ee41_port(static_cast<const std::uint64_t *>(inputs));
}

// ---- RingX87 natives (source_ring_x87_port.cpp) ----
#define SGN_RING_BRIDGE(name)                                                    \
    extern "C" std::uint64_t name##_port(std::uint64_t) noexcept;                \
    extern "C" std::uint64_t name(std::uint64_t operand) noexcept                \
    {                                                                            \
        return name##_port(operand);                                             \
    }

SGN_RING_BRIDGE(sgn_ring_x87n_fld32)
SGN_RING_BRIDGE(sgn_ring_x87n_fst32)
SGN_RING_BRIDGE(sgn_ring_x87n_fstp32)
SGN_RING_BRIDGE(sgn_ring_x87n_fadd32)
SGN_RING_BRIDGE(sgn_ring_x87n_fsub32)
SGN_RING_BRIDGE(sgn_ring_x87n_fmul32)
SGN_RING_BRIDGE(sgn_ring_x87n_fdivr32)
SGN_RING_BRIDGE(sgn_ring_x87n_fcom32)
SGN_RING_BRIDGE(sgn_ring_x87n_fcomp32)
SGN_RING_BRIDGE(sgn_ring_x87n_fld0)
SGN_RING_BRIDGE(sgn_ring_x87n_fld2)
SGN_RING_BRIDGE(sgn_ring_x87n_fld3)
SGN_RING_BRIDGE(sgn_ring_x87n_mul1)
SGN_RING_BRIDGE(sgn_ring_x87n_mul3)
SGN_RING_BRIDGE(sgn_ring_x87n_mul4)
SGN_RING_BRIDGE(sgn_ring_x87n_addp)
SGN_RING_BRIDGE(sgn_ring_x87n_pop3)
SGN_RING_BRIDGE(sgn_ring_x87n_pop0)
SGN_RING_BRIDGE(sgn_ring_x87n_sqrt)
SGN_RING_BRIDGE(sgn_ring_x87n_chs)
SGN_RING_BRIDGE(sgn_ring_x87n_abs)
SGN_RING_BRIDGE(sgn_ring_x87n_sub1)
SGN_RING_BRIDGE(sgn_ring_x87n_div1)
SGN_RING_BRIDGE(sgn_ring_x87n_exchange)
SGN_RING_BRIDGE(sgn_ring_x87n_sw)
SGN_RING_BRIDGE(sgn_ring_x87n_cw)
SGN_RING_BRIDGE(sgn_ring_x87n_load_cw)
SGN_RING_BRIDGE(sgn_ring_x87n_fistp64)

extern "C" void sgn_ring_x87_capture_port(void *) noexcept;
extern "C" void sgn_ring_x87_capture(void *image) noexcept
{
    sgn_ring_x87_capture_port(image);
}
extern "C" void sgn_ring_x87_restore_port(const void *) noexcept;
extern "C" void sgn_ring_x87_restore(const void *image) noexcept
{
    sgn_ring_x87_restore_port(image);
}
extern "C" std::uint64_t sgn_ring_x87_step_port(void *, std::uint32_t, std::uint64_t) noexcept;
extern "C" std::uint64_t sgn_ring_x87_step(void *image, std::uint32_t op, std::uint64_t operand) noexcept
{
    return sgn_ring_x87_step_port(image, op, operand);
}

// ---- CRT pow transport (source_scene_crt_power_port.cpp) ----
extern "C" std::uint32_t sgn_scene_crt_power_462bb0_port(void *) noexcept;
extern "C" std::uint32_t sgn_scene_crt_power_462bb0(void *scratch) noexcept
{
    return sgn_scene_crt_power_462bb0_port(scratch);
}

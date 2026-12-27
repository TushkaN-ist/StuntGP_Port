// Forwarding bridges from the recovered HUD asm entry spellings to the
// byte-verified C ports. Parameters forward verbatim; the glue names the
// MASM symbols, the Vita build resolves them through these aliases.
#include <cstdint>

extern "C" void sgn_hud_layout_x87_port(const std::uint32_t *value, const std::uint32_t *countdown, const std::uint32_t *input, std::uint32_t *out) noexcept;
extern "C" std::uint32_t sgn_hud_displacement_x87_port(const std::uint32_t *delta, std::uint32_t *layouts, const std::uint32_t *owner) noexcept;
extern "C" std::uint32_t sgn_hud_energy_ratio_x87_port(const std::uint64_t *owners) noexcept;
extern "C" std::uint32_t sgn_hud_energy_phase_x87_port(const std::uint32_t *phase) noexcept;
extern "C" std::uint32_t sgn_hud_energy_volume_x87_port(const std::uint32_t *level, const std::uint32_t *base) noexcept;
extern "C" void sgn_hud_energy_draw_x87_port(std::uint32_t *out, const std::uint32_t *motion, const std::uint32_t *element) noexcept;
extern "C" void sgn_hud_notice_first_x87_port(std::uint32_t *out, std::uint32_t ticks, std::uint32_t arg_r8, std::uint32_t *motion_out) noexcept;
extern "C" void sgn_hud_notice_second_x87_port(std::uint32_t *out, const std::uint32_t *motion, std::uint32_t arg_r8) noexcept;
extern "C" void sgn_hud_finish_x87_port(std::uint32_t *out, const std::uint32_t *motion, std::uint32_t arg_r8) noexcept;
extern "C" void sgn_hud_start_x87_port(std::uint32_t *out, const std::uint32_t *motion, std::uint32_t arg_r8) noexcept;
extern "C" std::uint32_t sgn_hud_wrong_y_x87_port(const std::uint32_t *value) noexcept;
extern "C" std::uint32_t sgn_hud_notice_y_x87_port(std::uint32_t frame) noexcept;



extern "C" void sgn_hud_layout_x87(const std::uint32_t *value,
                                        const std::uint32_t *countdown,
                                        const std::uint32_t *input,
                                        std::uint32_t *out) noexcept
{
    sgn_hud_layout_x87_port(value, countdown, input, out);
}

extern "C" std::uint32_t sgn_hud_displacement_x87(const std::uint32_t *delta,
                                                       std::uint32_t *layouts,
                                                       const std::uint32_t *owner) noexcept
{
    return sgn_hud_displacement_x87_port(delta, layouts, owner);
}

extern "C" std::uint32_t sgn_hud_energy_ratio_x87(const std::uint64_t *owners) noexcept
{
    return sgn_hud_energy_ratio_x87_port(owners);
}

extern "C" std::uint32_t sgn_hud_energy_phase_x87(const std::uint32_t *phase) noexcept
{
    return sgn_hud_energy_phase_x87_port(phase);
}

extern "C" std::uint32_t sgn_hud_energy_volume_x87(const std::uint32_t *level,
                                                        const std::uint32_t *base) noexcept
{
    return sgn_hud_energy_volume_x87_port(level, base);
}

extern "C" void sgn_hud_energy_draw_x87(std::uint32_t *out,
                                             const std::uint32_t *motion,
                                             const std::uint32_t *element) noexcept
{
    sgn_hud_energy_draw_x87_port(out, motion, element);
}

extern "C" void sgn_hud_notice_first_x87(std::uint32_t *out, std::uint32_t ticks,
                                              std::uint32_t arg_r8,
                                              std::uint32_t *motion_out) noexcept
{
    sgn_hud_notice_first_x87_port(out, ticks, arg_r8, motion_out);
}

extern "C" void sgn_hud_notice_second_x87(std::uint32_t *out,
                                               const std::uint32_t *motion,
                                               std::uint32_t arg_r8) noexcept
{
    sgn_hud_notice_second_x87_port(out, motion, arg_r8);
}

extern "C" void sgn_hud_finish_x87(std::uint32_t *out, const std::uint32_t *motion,
                                        std::uint32_t arg_r8) noexcept
{
    sgn_hud_finish_x87_port(out, motion, arg_r8);
}

extern "C" void sgn_hud_start_x87(std::uint32_t *out, const std::uint32_t *motion,
                                       std::uint32_t arg_r8) noexcept
{
    sgn_hud_start_x87_port(out, motion, arg_r8);
}

extern "C" std::uint32_t sgn_hud_wrong_y_x87(const std::uint32_t *value) noexcept
{
    return sgn_hud_wrong_y_x87_port(value);
}

extern "C" std::uint32_t sgn_hud_notice_y_x87(std::uint32_t frame) noexcept
{
    return sgn_hud_notice_y_x87_port(frame);
}

// MASM x64 -> C port (PS Vita / ARM): source_vehicle_draw_graph_x64.asm.
//
// shadow_pose_41c44c: raw word copies (position, forward, normal, scale x3)
// followed by forward += position for the first three components.
#include <bit>
#include <cstdint>

#include "source_projected_detail.hpp"

extern "C" std::uint32_t sgn_source_vehicle_detail_42b580_port(
    const std::uint32_t *point, const std::uint32_t *camera_pos,
    const std::uint32_t *camera_forward, const std::uint32_t *lens,
    const std::uint32_t *quality) noexcept
{
    // Differences widen to double explicitly (C++ float-minus-float would
    // round at 24 bits before the projection).
    const double dz = static_cast<double>(std::bit_cast<float>(point[2])) -
                      static_cast<double>(std::bit_cast<float>(camera_pos[2]));
    const double dy = static_cast<double>(std::bit_cast<float>(point[1])) -
                      static_cast<double>(std::bit_cast<float>(camera_pos[1]));
    const double dx = static_cast<double>(std::bit_cast<float>(point[0])) -
                      static_cast<double>(std::bit_cast<float>(camera_pos[0]));
    const auto level = sgn::retail::detail::projected_detail(dx,dy,dz,
        std::bit_cast<float>(camera_forward[0]),std::bit_cast<float>(camera_forward[1]),
        std::bit_cast<float>(camera_forward[2]),std::bit_cast<float>(*lens)) +
        sgn::retail::detail::detail_bias(*quality);
    return level > 3 ? 3 : level;
}

extern "C" void sgn_source_vehicle_shadow_pose_41c44c_port(
    std::uint32_t *pose, const void *const *owners) noexcept
{
    const auto *position = static_cast<const std::uint32_t *>(owners[0]);
    const auto *forward = static_cast<const std::uint32_t *>(owners[1]);
    const auto *normal = static_cast<const std::uint32_t *>(owners[2]);
    const auto *scale = static_cast<const std::uint32_t *>(owners[3]);
    pose[0] = position[0];
    pose[1] = position[1];
    pose[2] = position[2];
    pose[3] = position[3];
    pose[8] = forward[0];
    pose[9] = forward[1];
    pose[10] = forward[2];
    pose[11] = forward[3];
    pose[12] = normal[0];
    pose[13] = normal[1];
    pose[14] = normal[2];
    pose[15] = normal[3];
    pose[4] = scale[0]; // the same scale word three times
    pose[5] = scale[0];
    pose[6] = scale[0];
    pose[8] = std::bit_cast<std::uint32_t>(static_cast<float>(
        static_cast<double>(std::bit_cast<float>(pose[8])) +
        static_cast<double>(std::bit_cast<float>(pose[0]))));
    pose[9] = std::bit_cast<std::uint32_t>(static_cast<float>(
        static_cast<double>(std::bit_cast<float>(pose[9])) +
        static_cast<double>(std::bit_cast<float>(pose[1]))));
    pose[10] = std::bit_cast<std::uint32_t>(static_cast<float>(
        static_cast<double>(std::bit_cast<float>(pose[10])) +
        static_cast<double>(std::bit_cast<float>(pose[2]))));
}

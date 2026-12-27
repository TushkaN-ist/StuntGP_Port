#pragma once
#include "sgn/source_draw_pose.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace sgn::retail::detail
{
// 42AF3B and 42AFC3 point descriptor+0C at the pose after each queue
// identity. 42AF84 and 42B023 advance by exactly one 84-byte command.
// Admit the whole borrowed range once, including subranges for the sky
// and background. Keep source_draw_pose_reference as the sole address map.
inline std::optional<std::uint32_t> first_queue_pose(const WorldModelDrawState &draws,
                                                     std::span<const ModelDrawCommand> commands)
{
    static_assert(offsetof(ModelDrawCommand, pose) == 4 && sizeof(ModelDrawCommand) == 84);
    for (const auto *queue : {&draws.background, &draws.regular})
    {
        const auto &records = queue->records;
        // Don't subtract unrelated pointers. Validate the candidate pointer
        // itself before trusting the index, even for an empty input span.
        const auto delta = reinterpret_cast<std::uintptr_t>(commands.data()) -
                           reinterpret_cast<std::uintptr_t>(records.data());
        const auto index = delta / sizeof(ModelDrawCommand);
        if (index < records.size() && records.data() + index == commands.data() &&
            commands.size() <= records.size() - index)
            return source_draw_pose_reference(draws, records.front().pose) + std::uint32_t(delta);
    }
    return {};
}
} // namespace sgn::retail::detail

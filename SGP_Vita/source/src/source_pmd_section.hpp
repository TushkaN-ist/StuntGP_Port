#pragma once
#include "sgn/format_require.hpp"
#include "sgn/source_pmd_model.hpp"
#include <limits>

namespace sgn::retail::detail
{
inline SourcePmdByteView pmd_elements_in_section(const SourcePmdByteView &section, std::uint32_t at,
                                                 std::uint32_t count, std::uint32_t stride)
{
    const auto start = section.location().offset;
    format_check::require(at >= start && (at - start) % stride == 0, "PMD relocated pointer has wrong section/alignment");
    const auto bytes = std::uint64_t(count) * stride;
    format_check::require(bytes <= std::numeric_limits<std::uint32_t>::max(), "PMD projected span overflow");
    return section.subview(at - start, static_cast<std::uint32_t>(bytes));
}
} // namespace sgn::retail::detail

#pragma once
#include "sgn/vehicle_math.hpp"

extern "C" void sgn_vdp_multiply_44efd0(void *, const void *, const void *) noexcept;

namespace sgn::retail::detail
{
// 4139F0 consumes only the two direction rows of 44EFD0. Preserve the
// double operations and the final float rounding of each reached XYZ.
// The W lanes come from stack transports outside the numerical product.
inline void wheel_axes_4139f0(VehicleMatrix &out, const VehicleMatrix &rotation, const VehicleMatrix &steering)
{
#if defined(__VITA__) || defined(SGN_PMD_0158)
    for (unsigned i : {4u, 8u})
    {
        const double x = rotation[i], y = rotation[i + 1], z = rotation[i + 2];
        out[i]     = float(steering[8] * z + y * steering[4] + steering[0] * x);
        out[i + 1] = float(y * steering[5] + steering[1] * x + z * steering[9]);
        out[i + 2] = float(y * steering[6] + steering[2] * x + z * steering[10]);
    }
#else
    sgn_vdp_multiply_44efd0(out.data(), rotation.data(), steering.data());
#endif
}
} // namespace sgn::retail::detail

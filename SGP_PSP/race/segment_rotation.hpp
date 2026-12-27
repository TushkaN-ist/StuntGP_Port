#pragma once
#include "angle_index.hpp"
#include "sgn/retail_camera.hpp"

namespace sgn::retail
{
// The six springs normally have the same pitch and roll. Cache just this
// car's rotation for one tick, still rotating the previous segment's axis.
class SegmentRotation {
    float x{}, z{}, sx{}, sz{}, cx{1.f}, cz{1.f};
public:
    CameraVector operator()(const VehicleVector& a, CameraVector v, CameraMatrix* audit)
    {
        if (audit || a.y != 0.f)
            return camera_rotate_degrees({a.x,a.y,a.z,a.w},v,audit);
        if (a.x != x || a.z != z) {
            x=a.x; z=a.z;
            const auto ix=psp_angle_index(x), iz=psp_angle_index(z);
            sx=vehicle_tables::sine(ix); cx=vehicle_tables::sine(ix+2048);
            sz=vehicle_tables::sine(iz); cz=vehicle_tables::sine(iz+2048);
        }
        // 44FB00 with zero yaw. The camera and vehicle tables are identical.
        return {((sz*sx)*v.z - (sz*cx)*v.y) + cz*v.x,
                ((cz*cx)*v.y - (cz*sx)*v.z) + sz*v.x,
                cx*v.z + sx*v.y, v.w};
    }
};
} // namespace sgn::retail

#include "camera_model_basis.hpp"

namespace sgn::retail
{
CameraMatrix camera_model_view(const CameraState &camera, const CameraModelTransform &model, std::uint32_t part_count,
                               const CameraModelTransform *part) noexcept
{
    using namespace detail::camera_transform;
    return for_camera(model_basis(model, part_count > 1 ? part : nullptr), model.position, camera.position,
                      camera.world_to_camera_rotation);
}
CameraMatrix camera_world_view(const CameraState &camera) noexcept
{
    return camera_model_view(camera, CameraModelTransform{});
}
} // namespace sgn::retail

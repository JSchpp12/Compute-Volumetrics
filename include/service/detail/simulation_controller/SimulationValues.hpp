#pragma once

#include "FogType.hpp"
#include <star_volume/struct/ExpFogInfo.hpp>
#include <star_volume/struct/LinearFogInfo.hpp>
#include <star_volume/struct/MarchedFogInfo.hpp>

#include <glm/glm.hpp>

#include <optional>

namespace service::simulation_controller
{
/// @brief Camera changes the SimulationController applies to the active camera.
struct CameraValues
{
    /// @brief Absolute camera position to set, from the run's start_camera_position.
    std::optional<glm::vec3> position;
    /// @brief Raise the camera this far above its current position, from the run's
    /// initial_camera_height_above_ground.
    std::optional<float> heightAboveGround;
    std::optional<glm::vec3> viewDirection;
    std::optional<float> rotateRelativeYDegrees;
};

/// @brief The values a simulation stage update asks the SimulationController to set on the
/// volume and the camera. The simulation logic never touches the volume or camera itself.
struct SimulationValues
{
    CameraValues camera;
    std::optional<Fog::Type> fogType;
    /// @brief Present while linear fog is the active ramp; exactly one fog block is set per update.
    std::optional<star::volume::LinearFogInfo> linear;
    std::optional<star::volume::ExpFogInfo> exponential;
    std::optional<star::volume::MarchedFogInfo> marched;

    bool hasFogParameters() const noexcept
    {
        return fogType.has_value() || linear.has_value() || exponential.has_value() || marched.has_value();
    }
};
} // namespace service::simulation_controller

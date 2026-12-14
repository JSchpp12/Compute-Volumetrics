#pragma once

#include "FogType.hpp"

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

/// @brief The linear-fog values the SimulationController writes to the volume's fog state.
struct LinearFogValues
{
    float nearDist = 0.0f;
    float farDist = 0.0f;
};

/// @brief The exponential-fog values the SimulationController writes to the volume's fog state.
struct ExpFogValues
{
    float density = 0.0f;
};

/// @brief The marched-fog values the SimulationController writes to the volume's fog state.
struct MarchedFogValues
{
    float defaultDensity = 0.0f;
    float stepSizeDist = 0.0f;
    float stepSizeDistLight = 0.0f;
    float lightPropertyDirG = 0.0f;
    float sigmaAbsorption = 0.0f;
    float sigmaScattering = 0.0f;
    float densityMultiplier = 0.0f;
    float colorTransparencyCutoff = 0.0f;
    float distanceTransparencyCutoff = 0.0f;
    float lightExtinctionScale = 0.0f;
};

/// @brief The values a simulation stage update asks the SimulationController to set on the
/// volume and the camera. The simulation logic never touches the volume or camera itself.
struct SimulationValues
{
    CameraValues camera;
    std::optional<Fog::Type> fogType;
    /// @brief Present while linear fog is the active ramp; exactly one fog block is set per update.
    std::optional<LinearFogValues> linear;
    std::optional<ExpFogValues> exponential;
    std::optional<MarchedFogValues> marched;

    bool hasFogParameters() const noexcept
    {
        return fogType.has_value() || linear.has_value() || exponential.has_value() || marched.has_value();
    }
};
} // namespace service::simulation_controller

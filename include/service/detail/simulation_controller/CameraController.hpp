#pragma once

#include "service/detail/simulation_controller/SimulationValues.hpp"
#include "service/detail/simulation_controller/camera_controller/Circle.hpp"

#include <optional>
#include <variant>

namespace service::simulation_controller
{
class CameraController
{
  public:
    CameraController() = default;
    explicit CameraController(camera_controller::Circle controller);
    bool operator!() const;

    /// @brief Advances the sweep. @returns the camera changes the caller applies.
    CameraValues tick();
    /// @brief Restarts the sweep. @returns the camera changes the caller applies.
    CameraValues reset();
    std::optional<bool> isDone() const;
    const camera_controller::Circle *getCircleController() const;

  private:
    std::optional<std::variant<camera_controller::Circle>> m_controller = std::nullopt;
};
} // namespace service::simulation_controller
#pragma once

#include "service/detail/simulation_controller/CameraController.hpp"
#include "service/detail/simulation_controller/FogEnabler.hpp"
#include "service/detail/simulation_controller/SimulationSteps.hpp"
#include "structs/SelectedVolumeInfo.hpp"

#include <glm/glm.hpp>

#include <optional>
#include <string>

namespace service::simulation_controller
{
struct SimulationData
{
    SimulationSteps steps;
    CameraController cameraController;
    FogEnabler fogStatus;
    int initialCameraHeightAboveGround;
    std::optional<glm::vec3> startCameraPosition;
    std::string selectedSkybox;
    sim_controller::SelectedVolumeInfo selectedVolume;
};
} // namespace service::simulation_controller
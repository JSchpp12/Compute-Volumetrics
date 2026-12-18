#pragma once

#include "service/detail/simulation_controller/SimulationData.hpp"
#include "service/detail/simulation_controller/SimulationValues.hpp"
#include "structs/CameraSweepInfo.hpp"

#include <optional>

namespace service::simulation_controller
{
/// @brief One simulation run: the fog ramp and camera sweep over a single background.
/// Each update computes the values to set; applying them to the volume and camera happens
/// in the SimulationController.
class Simulation
{
  public:
    explicit Simulation(SimulationData definition);

    /// @brief Advances the run and computes the values to set.
    /// @return the values to set; camera placement is returned as an absolute position or a
    /// height above the camera's current position, never both.
    SimulationValues update();
    /// @brief Whether the run's first update already happened. A not-yet-primed run produces
    /// stage-start values (camera placement, initial fog type, sweep reset) on its next update.
    bool isPrimed() const noexcept;
    bool isComplete() const noexcept;
    std::optional<CameraSweepInfo> getCameraInfo() const noexcept;
    /// @brief Display name of the skybox this run is scoped to.
    [[nodiscard]] const std::string &getSelectedSkybox() const noexcept;
    /// @brief Resolved display name and source path of the volume selected for this run.
    [[nodiscard]] const sim_controller::SelectedVolumeInfo &getSelectedVolume() const noexcept;

  private:
    struct ProgressTrackingInfo
    {
        int stepCounter = 0;
        Fog::Type fogType = Fog::Type::sNone;
    };

    Fog::Type selectNextFogType() const;
    star::volume::LinearFogInfo linearValues(float t) const;
    star::volume::ExpFogInfo expValues(float t) const;
    star::volume::MarchedFogInfo marchedValues(float t) const;

    SimulationData m_definition;
    ProgressTrackingInfo m_progress;
    bool m_isPrimed = false;
};
} // namespace service::simulation_controller

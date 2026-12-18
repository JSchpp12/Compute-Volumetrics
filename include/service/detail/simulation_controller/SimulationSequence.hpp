#pragma once

#include "service/detail/simulation_controller/SimulationRuns.hpp"
#include "service/detail/simulation_controller/SimulationValues.hpp"
#include "structs/SelectedVolumeInfo.hpp"

#include <optional>
#include <string>
#include <variant>

namespace service::simulation_controller
{
/// @brief What a sequence update produced: the values to set on the volume and camera, plus
/// stage-transition flags for the active run and whole-sequence completion.
struct StageUpdate
{
    SimulationValues values;
    /// @brief Library display name of the skybox to select for the active run; set only when
    /// stageStarted is true.
    std::optional<std::string> skybox;
    bool stageStarted = false;
    bool stageDone = false;
    /// @brief Whether every run of the sequence has completed.
    bool sequenceDone = false;
};

/// @brief Owns the pending controller-file read and the runs it resolves to.
class SimulationSequence
{
  public:
    explicit SimulationSequence(PendingSimulationRuns pending);

    SimulationSequence(const SimulationSequence &) = delete;
    SimulationSequence &operator=(const SimulationSequence &) = delete;
    SimulationSequence(SimulationSequence &&) = default;
    SimulationSequence &operator=(SimulationSequence &&) = default;
    ~SimulationSequence() = default;

    /// @brief Advances the active run and collects the values to set. Resolves the read and
    /// rethrows a stored read failure.
    /// @return the values to set; `stageDone` is true when the active run finished during this update.
    StageUpdate update();
    /// @brief Moves to the next run when the active one is complete and another exists.
    void prepareNext();
    /// @brief Non-blocking completion of the active run; false while the read is unresolved.
    bool isComplete() const noexcept;
    /// @brief Camera sweep info of the active run. Resolves the read and rethrows a stored read failure.
    std::optional<CameraSweepInfo> getCameraInfo();
    /// @brief Resolved volume selection shared by the runs. Resolves the read and rethrows a stored read failure.
    sim_controller::SelectedVolumeInfo getSelectedVolume();

  private:
    void ensureBuilt();

    std::variant<PendingSimulationRuns, SimulationRuns> m_runs;
    std::optional<std::string> m_error;
    std::size_t m_current{0};
};
} // namespace service::simulation_controller

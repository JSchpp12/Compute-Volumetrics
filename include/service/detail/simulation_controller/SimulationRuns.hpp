#pragma once

#include "service/detail/simulation_controller/Simulation.hpp"

#include <future>
#include <utility>
#include <vector>

namespace service::simulation_controller
{
/// @brief The simulation runs a controller file describes, built on the IO worker.
using SimulationRuns = std::vector<Simulation>;

/// @brief Owns the in-flight controller-file read until the sequence needs the runs.
class PendingSimulationRuns
{
  public:
    PendingSimulationRuns() = default;
    explicit PendingSimulationRuns(std::future<SimulationRuns> future) : m_future(std::move(future))
    {
    }
    PendingSimulationRuns(const PendingSimulationRuns &) = delete;
    PendingSimulationRuns &operator=(const PendingSimulationRuns &) = delete;
    PendingSimulationRuns(PendingSimulationRuns &&) = default;
    PendingSimulationRuns &operator=(PendingSimulationRuns &&) = default;
    ~PendingSimulationRuns() = default;

    /// @brief Blocks until the IO worker satisfies the read. A second call throws.
    SimulationRuns get()
    {
        return m_future.get();
    }

  private:
    std::future<SimulationRuns> m_future;
};
} // namespace service::simulation_controller

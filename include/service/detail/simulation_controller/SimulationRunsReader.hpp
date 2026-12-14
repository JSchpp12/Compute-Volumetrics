#pragma once

#include "service/detail/simulation_controller/SimulationRuns.hpp"

#include <filesystem>
#include <future>

namespace service::simulation_controller
{
/// @brief Reads a controller file on the IO worker and builds the runs it describes.
class SimulationRunsReader
{
  public:
    /// @brief Parses `filePath` and publishes the runs, or the failure, through the future.
    /// @return 0 always.
    int operator()(const std::filesystem::path &filePath);

    /// @brief Future resolving once the read task runs. Call before moving the reader.
    [[nodiscard]] std::future<SimulationRuns> getFuture()
    {
        return m_result.get_future();
    }

  private:
    std::promise<SimulationRuns> m_result;
};
} // namespace service::simulation_controller

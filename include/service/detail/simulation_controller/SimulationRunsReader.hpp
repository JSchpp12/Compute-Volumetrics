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
    explicit SimulationRunsReader(std::filesystem::path volumesDirectory = {});

    /// @brief Parses `filePath`, resolves its selected volume in the volume library, and publishes the runs or the
    /// failure through the future.
    /// @return 0 always.
    int operator()(const std::filesystem::path &filePath);

    /// @brief Future resolving once the read task runs. Call before moving the reader.
    [[nodiscard]] std::future<SimulationRuns> getFuture()
    {
        return m_payload->result.get_future();
    }

  private:
    struct Payload
    {
        std::filesystem::path volumesDirectory;
        std::promise<SimulationRuns> result;
    };

    std::unique_ptr<Payload> m_payload{nullptr};
};
} // namespace service::simulation_controller

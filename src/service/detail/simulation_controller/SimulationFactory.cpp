#include "service/detail/simulation_controller/SimulationFactory.hpp"

#include "service/detail/simulation_controller/SimulationRunsReader.hpp"

#include <starlight/command/FileIO/ReadFromFile.hpp>
#include <starlight/core/CommandBus.hpp>
#include <starlight/core/Exceptions.hpp>
#include <starlight/job/tasks/IOTask.hpp>

#include <utility>

namespace service::simulation_controller
{
SimulationFactory::SimulationFactory(std::filesystem::path controllerFilePath)
    : m_controllerFilePath(std::move(controllerFilePath))
{
}

SimulationSequence SimulationFactory::build(star::core::CommandBus &cmdBus) const
{
    if (!std::filesystem::exists(m_controllerFilePath))
    {
        STAR_THROW("Provided controller file path does not exist: " + m_controllerFilePath.string());
    }

    SimulationRunsReader reader;
    auto future = reader.getFuture();

    auto payload = star::job::tasks::io::ReadPayload<SimulationRunsReader>{.filePath = m_controllerFilePath,
                                                                           .readFunction = std::move(reader)};
    cmdBus.submit(star::command::file_io::ReadFromFile{star::job::tasks::io::CreateReadTask(std::move(payload))});

    return SimulationSequence{PendingSimulationRuns{std::move(future)}};
}
} // namespace service::simulation_controller

#include "service/detail/simulation_controller/SimulationSequence.hpp"

#include <starlight/core/Exceptions.hpp>

#include <exception>
#include <utility>

namespace service::simulation_controller
{
SimulationSequence::SimulationSequence(PendingSimulationRuns pending) : m_runs(std::move(pending))
{
}

void SimulationSequence::ensureBuilt()
{
    if (auto *pending = std::get_if<PendingSimulationRuns>(&m_runs))
    {
        try
        {
            m_runs = std::move(*pending).get();
        }
        catch (const std::exception &e)
        {
            m_error = e.what();
            // Replace the pending alternative so no later call retries the consumed future.
            m_runs = SimulationRuns{};
        }
        catch (...)
        {
            m_error = "unknown simulation controller read failure";
            m_runs = SimulationRuns{};
        }
    }
}

void SimulationSequence::prepareNext()
{
    auto &runs = std::get<SimulationRuns>(m_runs);

    if (m_current + 1 < runs.size() && runs[m_current].isComplete())
    {
        m_current++;
    }
}

StageUpdate SimulationSequence::update()
{
    ensureBuilt();

    if (m_error.has_value())
    {
        STAR_THROW(*m_error);
    }

    auto &runs = std::get<SimulationRuns>(m_runs);
    if (m_current >= runs.size())
    {
        STAR_THROW("Simulation controller produced no runs");
    }

    const auto stageStarted = !runs[m_current].isPrimed();
    return StageUpdate{.values = runs[m_current].update(),
                       .skybox = stageStarted ? std::optional<std::string>{runs[m_current].getSelectedSkybox()}
                                              : std::nullopt,
                       .stageStarted = stageStarted,
                       .stageDone = runs[m_current].isComplete(),
                       .sequenceDone = isComplete()};
}

bool SimulationSequence::isComplete() const noexcept
{
    if (m_error.has_value())
    {
        return false;
    }

    const auto *runs = std::get_if<SimulationRuns>(&m_runs);
    if (runs == nullptr || m_current >= runs->size())
    {
        return false;
    }

    for (const auto &runs : *runs)
    {
        if (!runs.isComplete())
            return false;
    }

    if (m_current == runs->size() - 1 && runs->at(m_current).isComplete())
        return true;
    return false;
}

std::optional<CameraSweepInfo> SimulationSequence::getCameraInfo()
{
    ensureBuilt();

    if (m_error.has_value())
    {
        STAR_THROW(*m_error);
    }

    auto &runs = std::get<SimulationRuns>(m_runs);
    if (m_current >= runs.size())
    {
        STAR_THROW("Simulation controller produced no runs");
    }

    return runs[m_current].getCameraInfo();
}

sim_controller::SelectedVolumeInfo SimulationSequence::getSelectedVolume()
{
    ensureBuilt();

    if (m_error.has_value())
    {
        STAR_THROW(*m_error);
    }

    auto &runs = std::get<SimulationRuns>(m_runs);
    if (runs.empty())
    {
        STAR_THROW("Simulation controller produced no runs");
    }

    return runs.front().getSelectedVolume();
}
} // namespace service::simulation_controller

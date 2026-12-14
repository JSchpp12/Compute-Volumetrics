#pragma once

#include "service/detail/simulation_controller/SimulationSequence.hpp"

#include <filesystem>

namespace star::core
{
class CommandBus;
}

namespace service::simulation_controller
{
/// @brief Owns the controller-file path and turns it into a simulation sequence.
class SimulationFactory
{
  public:
    explicit SimulationFactory(std::filesystem::path controllerFilePath);

    /// @brief Validates the path and submits the controller-file read.
    /// @throws If the controller file does not exist.
    SimulationSequence build(star::core::CommandBus &cmdBus) const;

  private:
    std::filesystem::path m_controllerFilePath;
};
} // namespace service::simulation_controller

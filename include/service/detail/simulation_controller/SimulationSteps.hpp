#pragma once

#include <star_volume/struct/FogInfo.hpp>

namespace service::simulation_controller
{
struct SimulationSteps
{
    bool operator!()
    {
        return numSteps == 0;
    }
    star::volume::FogInfo start;
    star::volume::FogInfo fogInfoChanges;
    int numSteps = 0;
    
};
} // namespace service::simulation_controller
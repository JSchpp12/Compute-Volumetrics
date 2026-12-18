#pragma once

#include <star_volume/struct/FogInfo.hpp>

namespace service::simulation_controller
{
struct SimulationBounds
{
    star::volume::FogInfo start;
    star::volume::FogInfo stop;
    int numSteps;
};
} // namespace service::simulation_controller
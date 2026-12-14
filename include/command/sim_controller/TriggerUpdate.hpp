#pragma once

#include <star_common/IServiceCommandWithReply.hpp>

class SkyboxController;
class Volume;

namespace star
{
class StarCamera;
}

namespace sim_controller
{
namespace trigger_update
{
inline constexpr const char *GetTypeName()
{
    return "scTU";
}
} // namespace trigger_update

/// Contains what parameters controlled by the SimulationController were updated as result of the TriggerUpdate call
struct UpdateStatus
{
    bool stageStarted{false};
    bool stageDone{false};
    bool cameraViewDirection{false};
    bool cameraLocation{false};
    bool fogParameters{false};
};

struct TriggerUpdate : public star::common::IServiceCommandWithReply<UpdateStatus>
{
    static inline constexpr std::string_view GetUniqueTypeName()
    {
        return trigger_update::GetTypeName();
    }

    TriggerUpdate(Volume &volume, star::StarCamera &camera, SkyboxController &skyboxController)
        : volume(volume), camera(camera), skyboxController(skyboxController)
    {
    }

    Volume &volume;
    star::StarCamera &camera;
    SkyboxController &skyboxController;
};

} // namespace sim_controller
#pragma once

#include <star_common/IServiceCommand.hpp>

#include <star_skybox/struct/SkyboxInfo.hpp>

#include <string>
#include <string_view>

class Volume;

namespace star
{
class Light;
class StarCamera;
} // namespace star

namespace image_metrics
{
namespace trigger_capture
{
inline constexpr const char *GetTriggerCaptureCommandTypeName()
{
    return "imTc";
};
} // namespace trigger_capture

struct TriggerCapture : public star::common::IServiceCommand
{
    static inline constexpr std::string_view GetUniqueTypeName()
    {
        return trigger_capture::GetTriggerCaptureCommandTypeName();
    }

    TriggerCapture(std::string srcImagePath, star::skybox::SkyboxInfo activeSkyboxInfo, const star::Light &mainLight,
                   const Volume &volumeObject, const star::StarCamera &camera, uint16_t type)
        : star::common::IServiceCommand(std::move(type)), srcImagePath(std::move(srcImagePath)),
          activeSkyboxInfo(std::move(activeSkyboxInfo)), mainLight(mainLight), volumeObject(volumeObject),
          camera(camera)
    {
    }
    TriggerCapture(std::string srcImagePath, star::skybox::SkyboxInfo activeSkyboxInfo, const star::Light &mainLight,
                   const Volume &volumeObject, const star::StarCamera &camera)
        : srcImagePath(std::move(srcImagePath)), activeSkyboxInfo(std::move(activeSkyboxInfo)), mainLight(mainLight),
          volumeObject(volumeObject), camera(camera)
    {
    }

    std::string srcImagePath;
    star::skybox::SkyboxInfo activeSkyboxInfo;
    const star::Light &mainLight;
    const Volume &volumeObject;
    const star::StarCamera &camera;
};
} // namespace image_metrics
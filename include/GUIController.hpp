#pragma once

#ifdef STAR_ENABLE_PRESENTATION

#include <star_skybox/command/SkyboxTypes.hpp>

#include <optional>
#include <string>
#include <vector>

namespace star
{
class StarScene;
} // namespace star

class Volume;
class SkyboxController;
/// @brief Immediate-mode overlay. Its callbacks are the last phase's frameUpdate, which decides when edits land.
class GUIController
{
  public:
    GUIController() = default;
    /// @brief Borrow the scene/volume/skybox controller plus a one-time snapshot of the skybox
    /// library; the overlay reads the snapshot directly every frame.
    GUIController(star::StarScene *scene, Volume *volume, SkyboxController *controller,
                  const star::skybox::command::GetAllSkyboxRegistrationsReply &library)
        : m_scene(scene), m_volume(volume), m_skyboxController(controller), m_registrations(library.registrations),
          m_scanError(library.scanError)
    {
    }
    void draw();

  private:
    star::StarScene *m_scene = nullptr;
    Volume *m_volume = nullptr;
    SkyboxController *m_skyboxController = nullptr;
    std::vector<star::skybox::command::SkyboxRegistration> m_registrations;
    std::optional<std::string> m_scanError;
};

#endif

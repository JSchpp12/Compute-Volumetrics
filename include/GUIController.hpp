#pragma once

#ifdef STAR_ENABLE_PRESENTATION

#include <star_skybox/command/SkyboxTypes.hpp>

#include <span>
#include <string>
#include <utility>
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
                  std::span<const star::skybox::command::SkyboxRegistration> library)
        : m_scene(scene), m_volume(volume), m_skyboxController(controller),
          m_registrations(library.begin(), library.end())
    {
    }
    void draw();

  private:
    star::StarScene *m_scene = nullptr;
    Volume *m_volume = nullptr;
    SkyboxController *m_skyboxController = nullptr;
    std::vector<star::skybox::command::SkyboxRegistration> m_registrations;
};

#endif

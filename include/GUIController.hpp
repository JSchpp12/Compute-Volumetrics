#pragma once

#ifdef STAR_ENABLE_PRESENTATION

#include <star_volume/struct/FogInfo.hpp>

#include <star_skybox/command/SkyboxTypes.hpp>

#include <cfloat>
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
class VolumeController;

/// @brief Immediate-mode overlay. Its callbacks are the last phase's frameUpdate, which decides when edits land.
class GUIController
{
  public:
    GUIController() = default;
    /// @brief Borrow the scene/volume/skybox controller plus a one-time snapshot of the skybox
    /// library; the overlay reads the snapshot directly every frame.
    GUIController(star::StarScene *scene, Volume *volume, SkyboxController *controller,
                  VolumeController *volumeController,
                  std::span<const star::skybox::command::SkyboxRegistration> library)
        : m_scene(scene), m_volume(volume), m_skyboxController(controller), m_volumeController(volumeController),
          m_registrations(library.begin(), library.end())
    {
    }
    void draw();

  private:
    star::StarScene *m_scene{nullptr};
    Volume *m_volume{nullptr};
    SkyboxController *m_skyboxController{nullptr};
    VolumeController *m_volumeController{nullptr};
    std::vector<star::skybox::command::SkyboxRegistration> m_registrations;

    /// Drag ranges for the fog controls, as {min, max}.
    static constexpr std::pair<float, float> k_expGUIRange{0.000001f, 0.02f};
    static constexpr std::pair<float, float> k_nonNegativeGUIRange{0.0f, FLT_MAX};
    static constexpr std::pair<float, float> k_unitGUIRange{0.0f, 1.0f};
    static constexpr std::pair<float, float> k_signedUnitGUIRange{-1.0f, 1.0f};

    static void DrawFogSection(Volume &volume);
    static void DrawLinearFogControls(star::volume::LinearFogInfo &linear);
    static void DrawExpFogControls(star::volume::ExpFogInfo &exp);
    static void DrawMarchedFogControls(star::volume::MarchedFogInfo &marched);
};

#endif

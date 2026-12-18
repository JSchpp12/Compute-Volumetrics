#pragma once

#include <star_volume/struct/FogInfo.hpp>

#include <cstdint>

struct FinalizedInfo
{
    float linearFog_nearDist = 0.0f, linearFog_farDist = 0.0f, expFog_density = 0.0f,
          marchedFog_defaultDensity = 0.0f, marchedFog_sigmaAbsorption = 0.0f, marchedFog_sigmaScattering = 0.0f,
          marchedFog_lightPropertyDirG = 0.0f, marchedFog_stepSizeDist = 1.0f, marchedFog_stepSizeDist_light = 3.0f,
          marchedFog_densityMultiplier = 0.0f, marchedFog_colorTransparencyCutoff = 0.01f,
          marchedFog_distanceTransparencyCutoff = 0.01f, marchedFog_lightExtinctionScale = 1.0f,
          marchedFog_shadowBias = 0.01f;
    uint32_t marchedFog_maxNumSteps = 25600, vdb_gridType = 0;
};

/// @brief Produces the flat shader parameter block for a fog configuration.
class FogShaderParameterCalculator
{
  public:
    explicit FogShaderParameterCalculator(star::volume::FogInfo fogInfo);

    FinalizedInfo operator()() const;

  private:
    star::volume::FogInfo m_fogInfo;
};

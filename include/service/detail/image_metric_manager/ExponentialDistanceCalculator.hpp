#pragma once

#include "service/detail/image_metric_manager/DistanceCalculationResult.hpp"

#include <star_volume/util/to_shader/FinalizedInfo.hpp>

namespace service::image_metric_manager
{

/// @brief Computes the visibility distance of the exponential fog model as the distance from the camera at which @ref
/// cutoffPerceptionPercentage of the scene contrast has been lost to fog.
class ExponentialDistanceCalculator
{
  public:
    explicit ExponentialDistanceCalculator(const star::volume::to_shader::FinalizedInfo &finalized,
                                           const float cutoffPerceptionPercentage = 0.95f)
        : m_finalizedInfo(&finalized), m_cutoffPerceptionPercentage(cutoffPerceptionPercentage)
    {
    }

    DistanceCalculationResult operator()() const noexcept;

  private:
    /// @brief Shader-space fog parameters from @ref star::volume::to_shader::FinalizedInfo::expFog_density
    const star::volume::to_shader::FinalizedInfo *m_finalizedInfo{nullptr};
    /// @brief Portion of scene contrast that must be lost to fog for a pixel to be considered "not visible"
    float m_cutoffPerceptionPercentage{0.95f};
};
} // namespace service::image_metric_manager

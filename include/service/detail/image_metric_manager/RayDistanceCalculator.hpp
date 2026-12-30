#pragma once

#include "service/detail/image_metric_manager/DistanceCalculationResult.hpp"

#include <cstdint>
#include <span>

namespace service::image_metric_manager
{
/// @brief Computes per-ray visibility distance statistics from the ray distance data gathered by the marched fog
/// renderer(s).
class RayDistanceCalculator
{
  public:
    RayDistanceCalculator(std::span<const float> distances, std::span<const uint32_t> validityMask) noexcept;

    DistanceCalculationResult operator()() const noexcept;

  private:
    /// @brief Non-owning view of the mapped ray distance data gathered by the marched fog renderer(s).
    std::span<const float> m_distances;
    /// @brief Non-owning view of the ray validity mask matching @ref m_distances.
    std::span<const uint32_t> m_validityMask;
};
} // namespace service::image_metric_manager

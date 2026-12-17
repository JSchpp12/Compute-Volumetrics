#pragma once

#include "service/detail/image_metric_manager/DistanceCalculationResult.hpp"
#include "service/detail/image_metric_manager/SharedBufferHandle.hpp"

#include <memory>

namespace service::image_metric_manager
{

/// @brief Computes per-ray visibility distance statistics from the ray distance data gathered by the marched fog
/// renderer(s).
class RayDistanceCalculator
{
  public:
    explicit RayDistanceCalculator(std::shared_ptr<SharedBufferHandle> bufferHandle);

    DistanceCalculationResult calculate() const noexcept;

  private:
    /// @brief Handle to the shared buffer holding the ray distance data gathered by the marched fog renderer(s).
    std::shared_ptr<SharedBufferHandle> m_bufferHandle;
};
} // namespace service::image_metric_manager

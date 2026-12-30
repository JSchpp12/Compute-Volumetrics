#include "service/detail/image_metric_manager/ExponentialDistanceCalculator.hpp"

#include <cassert>
#include <cmath>

namespace service::image_metric_manager
{

DistanceCalculationResult ExponentialDistanceCalculator::operator()() const noexcept
{
    assert(m_finalizedInfo != nullptr &&
           "Finalized shader info must remain valid for the duration of the ExponentialDistanceCalculator lifetime");

    if (m_finalizedInfo->expFog_density <= 0.0f)
    {
        return std::unexpected(DistanceCalculatorException{DistanceCalculatorError::invalidExponentialDensity});
    }

    if (m_cutoffPerceptionPercentage <= 0.0f || m_cutoffPerceptionPercentage >= 1.0f)
    {
        return std::unexpected(DistanceCalculatorException{DistanceCalculatorError::invalidCutoffPerceptionPercentage});
    }

    auto calculateSimpleDistance = [](const double &density, const double &cutoff) -> double {
        return -std::log(1.0 - cutoff) / density;
    };

    return VisibilityDistanceInfo{.cutoffPerceptionPercentage = m_cutoffPerceptionPercentage,
                                  .rayMetrics = std::nullopt,
                                  .simpleDistance =
                                      calculateSimpleDistance(static_cast<double>(m_finalizedInfo->expFog_density),
                                                              static_cast<double>(m_cutoffPerceptionPercentage))};
}

} // namespace service::image_metric_manager

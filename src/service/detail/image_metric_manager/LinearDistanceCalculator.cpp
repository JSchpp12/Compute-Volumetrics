#include "service/detail/image_metric_manager/LinearDistanceCalculator.hpp"

#include <cassert>

namespace service::image_metric_manager
{

DistanceCalculationResult LinearDistanceCalculator::operator()() const noexcept
{
    assert(m_finalizedInfo != nullptr &&
           "Finalized shader info must remain valid for the duration of the LinearDistanceCalculator lifetime");

    if (m_finalizedInfo->linearFog_farDist < m_finalizedInfo->linearFog_nearDist)
    {
        return std::unexpected(DistanceCalculatorException{DistanceCalculatorError::invalidLinearFogRange});
    }

    if (m_cutoffPerceptionPercentage <= 0.0f || m_cutoffPerceptionPercentage >= 1.0f)
    {
        return std::unexpected(DistanceCalculatorException{DistanceCalculatorError::invalidCutoffPerceptionPercentage});
    }

    auto calculateSimpleDistance = [](const double &near, const double &far, const double &cutoff) -> double {
        return near + cutoff * (far - near);
    };

    return VisibilityDistanceInfo{.cutoffPerceptionPercentage = m_cutoffPerceptionPercentage,
                                  .rayMetrics = std::nullopt,
                                  .simpleDistance =
                                      calculateSimpleDistance(static_cast<double>(m_finalizedInfo->linearFog_nearDist),
                                                              static_cast<double>(m_finalizedInfo->linearFog_farDist),
                                                              static_cast<double>(m_cutoffPerceptionPercentage))};
}

} // namespace service::image_metric_manager

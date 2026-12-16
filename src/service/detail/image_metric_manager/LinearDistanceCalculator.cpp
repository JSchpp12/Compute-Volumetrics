#include "service/detail/image_metric_manager/LinearDistanceCalculator.hpp"

namespace service::image_metric_manager
{

DistanceCalculationResult LinearDistanceCalculator::calculate() const noexcept
{
    if (this->farDist < this->nearDist)
    {
        return std::unexpected(DistanceCalculatorException{DistanceCalculatorError::invalidLinearFogRange});
    }

    if (this->cutoffPerceptionPercentage <= 0.0f || this->cutoffPerceptionPercentage >= 1.0f)
    {
        return std::unexpected(DistanceCalculatorException{DistanceCalculatorError::invalidCutoffPerceptionPercentage});
    }

    const double nearDist = static_cast<double>(this->nearDist);
    const double farDist = static_cast<double>(this->farDist);
    const double cutoffValue = static_cast<double>(this->cutoffPerceptionPercentage);

    return VisibilityDistanceInfo{.cutoffPerceptionPercentage = cutoffPerceptionPercentage,
                                  .rayMetrics = std::nullopt,
                                  .simpleDistance = nearDist + cutoffValue * (farDist - nearDist)};
}

} // namespace service::image_metric_manager

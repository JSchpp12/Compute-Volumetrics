#include "service/detail/image_metric_manager/ExponentialDistanceCalculator.hpp"

namespace service::image_metric_manager
{

DistanceCalculationResult ExponentialDistanceCalculator::calculate() const noexcept
{
    if (this->density <= 0.0f)
    {
        return std::unexpected(DistanceCalculatorException{DistanceCalculatorError::invalidExponentialDensity});
    }

    if (this->cutoffPerceptionPercentage <= 0.0f || this->cutoffPerceptionPercentage >= 1.0f)
    {
        return std::unexpected(DistanceCalculatorException{DistanceCalculatorError::invalidCutoffPerceptionPercentage});
    }

    const double density = static_cast<double>(this->density);
    const double cutoffValue = static_cast<double>(this->cutoffPerceptionPercentage);

    return VisibilityDistanceInfo{.cutoffPerceptionPercentage = this->cutoffPerceptionPercentage,
                                  .rayMetrics = std::nullopt,
                                  .simpleDistance = -std::log(1.0 - cutoffValue) / density};
}

} // namespace service::image_metric_manager

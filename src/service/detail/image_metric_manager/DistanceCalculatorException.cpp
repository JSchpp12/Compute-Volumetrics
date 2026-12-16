#include "service/detail/image_metric_manager/DistanceCalculatorException.hpp"

namespace service::image_metric_manager
{

const char *to_error_message(const DistanceCalculatorError &error) noexcept
{
    switch (error)
    {
    case DistanceCalculatorError::invalidExponentialDensity:
        return "Exponential fog density must be greater than zero to calculate a visibility distance";
    case DistanceCalculatorError::invalidCutoffPerceptionPercentage:
        return "Distance calculator cutoff perception percentage must be in the range (0.0, 1.0)";
    case DistanceCalculatorError::invalidLinearFogRange:
        return "Linear fog far distance must be greater than or equal to the near distance";
    case DistanceCalculatorError::missingRayDistanceBuffer:
        return "Ray distance metrics require a shared buffer handle that is not null";
    case DistanceCalculatorError::unmappedRayDistanceData:
        return "Ray distance metrics require the shared buffer to be mapped before calculation";
    case DistanceCalculatorError::mismatchedRayDataBufferCounts:
        return "Ray distance and valid ray mask buffers have different element counts";
    }

    return "Unknown distance calculator error";
}

std::string to_string(const DistanceCalculatorError &error)
{
    return to_error_message(error);
}

} // namespace service::image_metric_manager

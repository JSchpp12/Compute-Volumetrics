#pragma once

#include "service/detail/image_metric_manager/DistanceCalculatorException.hpp"
#include "service/detail/image_metric_manager/VisibilityDistanceInfo.hpp"

#include <expected>

namespace service::image_metric_manager
{

using DistanceCalculationResult = std::expected<VisibilityDistanceInfo, DistanceCalculatorException>;
} // namespace service::image_metric_manager

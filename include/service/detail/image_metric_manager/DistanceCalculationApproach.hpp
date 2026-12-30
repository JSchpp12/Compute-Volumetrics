#pragma once

#include "service/detail/image_metric_manager/ExponentialDistanceCalculator.hpp"
#include "service/detail/image_metric_manager/LinearDistanceCalculator.hpp"
#include "service/detail/image_metric_manager/RayDistanceCalculator.hpp"

#include <variant>

namespace service::image_metric_manager
{

using DistanceCalculationApproach =
    std::variant<ExponentialDistanceCalculator, LinearDistanceCalculator, RayDistanceCalculator>;
} // namespace service::image_metric_manager

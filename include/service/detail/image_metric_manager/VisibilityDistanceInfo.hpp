#pragma once

#include "service/detail/image_metric_manager/RayVisibilityMetrics.hpp"

#include <optional>

namespace service::image_metric_manager
{
struct VisibilityDistanceInfo
{
    float cutoffPerceptionPercentage{0.0f};
    std::optional<RayVisibilityMetrics> rayMetrics{std::nullopt};
    std::optional<double> simpleDistance{std::nullopt};
};
} // namespace service::image_metric_manager

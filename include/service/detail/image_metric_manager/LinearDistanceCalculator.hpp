#pragma once

#include "service/detail/image_metric_manager/DistanceCalculationResult.hpp"

namespace service::image_metric_manager
{

/// @brief Computes the visibility distance of the linear fog model as the distance from the camera at which @ref
/// cutoffPerceptionPercentage of the scene contrast has been lost to fog.
struct LinearDistanceCalculator
{
    LinearDistanceCalculator(const float nearDist, const float farDist, const float cutoffPerceptionPercentage = 0.95f)
        : nearDist(nearDist), farDist(farDist), cutoffPerceptionPercentage(cutoffPerceptionPercentage)
    {
    }

    // distance from the camera at which fog begins -- fogAmount = 0.0
    float nearDist{0.0f};
    // distance from the camera at which fog is complete -- fogAmount = 1.0
    float farDist{0.0f};
    // portion of scene contrast that must be lost to fog for a pixel to be considered "not visible"
    float cutoffPerceptionPercentage{0.95f};

    DistanceCalculationResult calculate() const noexcept;
};
} // namespace service::image_metric_manager

#pragma once

#include <exception>

namespace service::image_metric_manager
{

/// Reason that a distance calculator could not produce a visibility distance.
enum class DistanceCalculatorError
{
    invalidExponentialDensity,
    invalidCutoffPerceptionPercentage,
    invalidLinearFogRange,
    missingRayDistanceBuffer,
    unmappedRayDistanceData,
    mismatchedRayDataBufferCounts,
};

/// Carries the error kind that prevented a visibility distance from being calculated.
/// Stores only the enum, so constructing it on the error path performs no allocation.
class DistanceCalculatorException : public std::exception
{
  public:
    explicit DistanceCalculatorException(const DistanceCalculatorError &error) noexcept : m_error(error)
    {
    }

    const char *what() const noexcept override;

  private:
    DistanceCalculatorError m_error;
};
} // namespace service::image_metric_manager

#include "service/detail/image_metric_manager/RayDistanceCalculator.hpp"

#include <algorithm>
#include <cstdint>
#include <execution>
#include <limits>
#include <numeric>
#include <ranges>
#include <span>
#include <vector>

namespace service::image_metric_manager
{

static double CalcMedian(std::vector<float> &elements)
{
    auto middle = elements.begin() + elements.size() / 2;
    std::ranges::nth_element(elements.begin(), middle, elements.end());

    if (elements.size() % 2 != 0)
    {
        return *middle;
    }
    else
    {
        // Even number of elements: mid is the upper-middle element.
        // We find the lower-middle element, which is the largest element
        // in the subrange before 'middle'.
        auto leftMax = std::max_element(elements.begin(), middle);
        return (*middle + *leftMax) / 2.0;
    }
}

static double CalcMedian(const std::span<const float> &distanceSpan, const std::span<const uint32_t> &validMaskSpan)
{
    auto filtered = std::views::zip(distanceSpan, validMaskSpan) |
                    std::views::filter([](const auto &pair) -> bool { return std::get<1>(pair) == 1u; }) |
                    std::views::transform([](const auto &pair) -> float { return std::get<0>(pair); });
    if (filtered.empty())
        return std::numeric_limits<double>::quiet_NaN();

    std::vector<float> filteredDistances(filtered.begin(), filtered.end());
    return CalcMedian(filteredDistances);
}

static RayVisibilityMetrics CalcVisDistanceFromMappedData(const float *distances, size_t distanceCount,
                                                          const uint32_t *validMask, size_t maskCount)
{
    std::span<const float> distanceSpan{distances, distanceCount};
    std::span<const uint32_t> validMaskSpan{validMask, maskCount};

    RayVisibilityMetrics result{{std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN(),
                                 std::numeric_limits<double>::quiet_NaN(), 0},
                                {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN(),
                                 std::numeric_limits<double>::quiet_NaN(), 0}};

    if (!distanceSpan.empty())
    {
        const int numValidRays = std::transform_reduce(validMaskSpan.begin(), validMaskSpan.end(), 0, std::plus<>(),
                                                       [](uint32_t x) -> int { return static_cast<int>(x); });

        result.excludingInvalidRays.rayCount = numValidRays;
        result.includingInvalidRays.rayCount = static_cast<int>(distanceSpan.size());

        const double includingInvalidSum =
            std::transform_reduce(std::execution::unseq, distanceSpan.begin(), distanceSpan.end(), 0.0,
                                  std::plus<double>(), [](float d) { return static_cast<double>(d); });

        const double excludingInvalidSum = std::transform_reduce(
            std::execution::unseq, distanceSpan.begin(), distanceSpan.end(), validMaskSpan.begin(), 0.0,
            std::plus<double>(), [](const float distance, const uint32_t valid) {
                return static_cast<double>(distance) * static_cast<double>(valid);
            });

        const double includingInvalidMin = std::transform_reduce(
            std::execution::unseq, distanceSpan.begin(), distanceSpan.end(), validMaskSpan.begin(),
            std::numeric_limits<double>::infinity(),
            [](const double lhs, const double rhs) { return std::min(lhs, rhs); },
            [](const float distance, const uint32_t) { return static_cast<double>(distance); });

        const double excludingInvalidMin = std::transform_reduce(
            std::execution::unseq, distanceSpan.begin(), distanceSpan.end(), validMaskSpan.begin(),
            std::numeric_limits<double>::infinity(),
            [](const double lhs, const double rhs) { return std::min(lhs, rhs); },
            [](const float distance, const uint32_t valid) {
                return valid > 0u ? static_cast<double>(distance) : std::numeric_limits<double>::infinity();
            });

        result.excludingInvalidRays.median = CalcMedian(distanceSpan, validMaskSpan);
        {
            std::vector<float> medianWorkingData(distanceSpan.begin(), distanceSpan.end());
            result.includingInvalidRays.median = CalcMedian(medianWorkingData);
        }

        result.includingInvalidRays.average = includingInvalidSum / static_cast<double>(distanceSpan.size());
        result.excludingInvalidRays.average = static_cast<double>(numValidRays) > 0.0
                                                  ? excludingInvalidSum / static_cast<double>(numValidRays)
                                                  : std::numeric_limits<double>::quiet_NaN();
        result.includingInvalidRays.minimum = includingInvalidMin;
        result.excludingInvalidRays.minimum =
            static_cast<double>(numValidRays) > 0.0 ? excludingInvalidMin : std::numeric_limits<double>::quiet_NaN();
    }

    return result;
}

RayDistanceCalculator::RayDistanceCalculator(std::shared_ptr<SharedBufferHandle> bufferHandle)
    : m_bufferHandle(std::move(bufferHandle))
{
}

DistanceCalculationResult RayDistanceCalculator::calculate() const noexcept
{
    if (m_bufferHandle == nullptr)
    {
        return std::unexpected(DistanceCalculatorException{DistanceCalculatorError::missingRayDistanceBuffer});
    }

    const size_t distanceCount = m_bufferHandle->getRayDistanceElementCount();
    const size_t maskCount = m_bufferHandle->getRayAtCutoffDistElementCount();

    if (distanceCount != maskCount)
    {
        return std::unexpected(DistanceCalculatorException{DistanceCalculatorError::mismatchedRayDataBufferCounts});
    }

    const float *distances = m_bufferHandle->getMappedRayDistanceData();
    const uint32_t *validMask = m_bufferHandle->getMappedRayAtCutoffDistData();

    if (distanceCount > 0 && (distances == nullptr || validMask == nullptr))
    {
        return std::unexpected(DistanceCalculatorException{DistanceCalculatorError::unmappedRayDistanceData});
    }

    return VisibilityDistanceInfo{.cutoffPerceptionPercentage = 0.95f,
                                  .rayMetrics =
                                      CalcVisDistanceFromMappedData(distances, distanceCount, validMask, maskCount),
                                  .simpleDistance = std::nullopt};
}

} // namespace service::image_metric_manager

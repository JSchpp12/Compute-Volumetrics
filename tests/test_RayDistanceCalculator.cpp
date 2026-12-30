#include "service/detail/image_metric_manager/RayDistanceCalculator.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace
{
using service::image_metric_manager::DistanceCalculationResult;
using service::image_metric_manager::RayDistanceCalculator;
using service::image_metric_manager::RayDistanceStats;

constexpr double kDistanceTolerance = 1.0e-4;

/// Fails the current test and returns false when `result` holds an error instead of a distance.
bool ExpectSuccess(const DistanceCalculationResult &result)
{
    if (!result.has_value())
    {
        ADD_FAILURE() << "Expected a visibility distance but got error: " << result.error().what();
        return false;
    }

    return true;
}

template <size_t N>
DistanceCalculationResult Calculate(const std::array<float, N> &distances, const std::array<uint32_t, N> &validityMask)
{
    const RayDistanceCalculator calculator{std::span<const float>{distances}, std::span<const uint32_t>{validityMask}};
    return calculator();
}
} // namespace

TEST(RayDistanceCalculator, AllValidOddCountComputesExpectedStatistics)
{
    const auto distances = std::array<float, 3>{1.0f, 2.0f, 3.0f};
    const auto validityMask = std::array<uint32_t, 3>{1u, 1u, 1u};

    const auto result = Calculate(distances, validityMask);

    ASSERT_TRUE(ExpectSuccess(result));
    ASSERT_TRUE(result->rayMetrics.has_value());
    EXPECT_FALSE(result->simpleDistance.has_value());
    EXPECT_FLOAT_EQ(result->cutoffPerceptionPercentage, 0.95f);

    const RayDistanceStats &including = result->rayMetrics->includingInvalidRays;
    const RayDistanceStats &excluding = result->rayMetrics->excludingInvalidRays;
    EXPECT_NEAR(including.average, 2.0, kDistanceTolerance);
    EXPECT_NEAR(including.minimum, 1.0, kDistanceTolerance);
    EXPECT_NEAR(including.median, 2.0, kDistanceTolerance);
    EXPECT_EQ(including.rayCount, 3);
    EXPECT_NEAR(excluding.average, 2.0, kDistanceTolerance);
    EXPECT_NEAR(excluding.minimum, 1.0, kDistanceTolerance);
    EXPECT_NEAR(excluding.median, 2.0, kDistanceTolerance);
    EXPECT_EQ(excluding.rayCount, 3);
}

TEST(RayDistanceCalculator, AllValidEvenCountAveragesTwoMiddleValuesForMedian)
{
    const auto distances = std::array<float, 4>{4.0f, 1.0f, 3.0f, 2.0f};
    const auto validityMask = std::array<uint32_t, 4>{1u, 1u, 1u, 1u};

    const auto result = Calculate(distances, validityMask);

    ASSERT_TRUE(ExpectSuccess(result));
    ASSERT_TRUE(result->rayMetrics.has_value());

    const RayDistanceStats &including = result->rayMetrics->includingInvalidRays;
    EXPECT_NEAR(including.average, 2.5, kDistanceTolerance);
    EXPECT_NEAR(including.minimum, 1.0, kDistanceTolerance);
    EXPECT_NEAR(including.median, 2.5, kDistanceTolerance);
    EXPECT_EQ(including.rayCount, 4);
}

TEST(RayDistanceCalculator, InvalidRaysAreExcludedFromExcludingStatistics)
{
    const auto distances = std::array<float, 4>{1.0f, 2.0f, 3.0f, 4.0f};
    const auto validityMask = std::array<uint32_t, 4>{1u, 0u, 1u, 0u};

    const auto result = Calculate(distances, validityMask);

    ASSERT_TRUE(ExpectSuccess(result));
    ASSERT_TRUE(result->rayMetrics.has_value());

    const RayDistanceStats &including = result->rayMetrics->includingInvalidRays;
    EXPECT_NEAR(including.average, 2.5, kDistanceTolerance);
    EXPECT_NEAR(including.minimum, 1.0, kDistanceTolerance);
    EXPECT_NEAR(including.median, 2.5, kDistanceTolerance);
    EXPECT_EQ(including.rayCount, 4);

    const RayDistanceStats &excluding = result->rayMetrics->excludingInvalidRays;
    EXPECT_NEAR(excluding.average, 2.0, kDistanceTolerance);
    EXPECT_NEAR(excluding.minimum, 1.0, kDistanceTolerance);
    EXPECT_NEAR(excluding.median, 2.0, kDistanceTolerance);
    EXPECT_EQ(excluding.rayCount, 2);
}

TEST(RayDistanceCalculator, InvalidRayDistancesDoNotLeakIntoExcludingStatistics)
{
    // The invalid ray's distance would dominate the including-invalid statistics.
    const auto distances = std::array<float, 3>{5.0f, 1.0f, 100.0f};
    const auto validityMask = std::array<uint32_t, 3>{1u, 1u, 0u};

    const auto result = Calculate(distances, validityMask);

    ASSERT_TRUE(ExpectSuccess(result));
    ASSERT_TRUE(result->rayMetrics.has_value());

    const RayDistanceStats &including = result->rayMetrics->includingInvalidRays;
    EXPECT_NEAR(including.average, 106.0 / 3.0, kDistanceTolerance);
    EXPECT_NEAR(including.minimum, 1.0, kDistanceTolerance);
    EXPECT_NEAR(including.median, 5.0, kDistanceTolerance);
    EXPECT_EQ(including.rayCount, 3);

    const RayDistanceStats &excluding = result->rayMetrics->excludingInvalidRays;
    EXPECT_NEAR(excluding.average, 3.0, kDistanceTolerance);
    EXPECT_NEAR(excluding.minimum, 1.0, kDistanceTolerance);
    EXPECT_NEAR(excluding.median, 3.0, kDistanceTolerance);
    EXPECT_EQ(excluding.rayCount, 2);
}

TEST(RayDistanceCalculator, AllInvalidRaysYieldNaNAggregatesButStillCountAllRays)
{
    const auto distances = std::array<float, 2>{1.0f, 2.0f};
    const auto validityMask = std::array<uint32_t, 2>{0u, 0u};

    const auto result = Calculate(distances, validityMask);

    ASSERT_TRUE(ExpectSuccess(result));
    ASSERT_TRUE(result->rayMetrics.has_value());

    const RayDistanceStats &including = result->rayMetrics->includingInvalidRays;
    EXPECT_NEAR(including.average, 1.5, kDistanceTolerance);
    EXPECT_NEAR(including.minimum, 1.0, kDistanceTolerance);
    EXPECT_NEAR(including.median, 1.5, kDistanceTolerance);
    EXPECT_EQ(including.rayCount, 2);

    const RayDistanceStats &excluding = result->rayMetrics->excludingInvalidRays;
    EXPECT_TRUE(std::isnan(excluding.average));
    EXPECT_TRUE(std::isnan(excluding.minimum));
    EXPECT_TRUE(std::isnan(excluding.median));
    EXPECT_EQ(excluding.rayCount, 0);
}

TEST(RayDistanceCalculator, SingleRayIsHandled)
{
    const auto distances = std::array<float, 1>{7.0f};
    const auto validityMask = std::array<uint32_t, 1>{1u};

    const auto result = Calculate(distances, validityMask);

    ASSERT_TRUE(ExpectSuccess(result));
    ASSERT_TRUE(result->rayMetrics.has_value());

    const RayDistanceStats &excluding = result->rayMetrics->excludingInvalidRays;
    EXPECT_NEAR(excluding.average, 7.0, kDistanceTolerance);
    EXPECT_NEAR(excluding.minimum, 7.0, kDistanceTolerance);
    EXPECT_NEAR(excluding.median, 7.0, kDistanceTolerance);
    EXPECT_EQ(excluding.rayCount, 1);
}

TEST(RayDistanceCalculator, EmptyInputsAreRejectedAsMissingBuffer)
{
    const RayDistanceCalculator calculator{std::span<const float>{}, std::span<const uint32_t>{}};

    const auto result = calculator();

    ASSERT_FALSE(result.has_value());
    EXPECT_NE(std::string_view{result.error().what()}.find("shared buffer handle"), std::string_view::npos);
}

TEST(RayDistanceCalculator, MismatchedBufferCountsAreRejected)
{
    const auto distances = std::array<float, 2>{1.0f, 2.0f};
    const auto validityMask = std::array<uint32_t, 3>{1u, 1u, 1u};

    const RayDistanceCalculator calculator{std::span<const float>{distances}, std::span<const uint32_t>{validityMask}};

    const auto result = calculator();

    ASSERT_FALSE(result.has_value());
    EXPECT_NE(std::string_view{result.error().what()}.find("different element counts"), std::string_view::npos);
}

TEST(RayDistanceCalculator, UnmappedDistanceDataIsRejected)
{
    const auto validityMask = std::array<uint32_t, 2>{1u, 1u};
    const std::span<const float> unmappedDistances{static_cast<const float *>(nullptr), validityMask.size()};

    const RayDistanceCalculator calculator{unmappedDistances, std::span<const uint32_t>{validityMask}};

    const auto result = calculator();

    ASSERT_FALSE(result.has_value());
    EXPECT_NE(std::string_view{result.error().what()}.find("mapped"), std::string_view::npos);
}

TEST(RayDistanceCalculator, UnmappedValidityMaskIsRejected)
{
    const auto distances = std::array<float, 2>{1.0f, 2.0f};
    const std::span<const uint32_t> unmappedMask{static_cast<const uint32_t *>(nullptr), distances.size()};

    const RayDistanceCalculator calculator{std::span<const float>{distances}, unmappedMask};

    const auto result = calculator();

    ASSERT_FALSE(result.has_value());
    EXPECT_NE(std::string_view{result.error().what()}.find("mapped"), std::string_view::npos);
}

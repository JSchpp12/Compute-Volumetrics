#include "service/detail/image_metric_manager/LinearDistanceCalculator.hpp"

#include <star_volume/util/to_shader/FinalizedInfo.hpp>

#include <gtest/gtest.h>

#include <string>
#include <string_view>

namespace
{
using service::image_metric_manager::LinearDistanceCalculator;

constexpr double kDistanceTolerance = 1.0e-4;

star::volume::to_shader::FinalizedInfo MakeFinalized(const float nearDist, const float farDist)
{
    star::volume::to_shader::FinalizedInfo finalized{};
    finalized.linearFog_nearDist = nearDist;
    finalized.linearFog_farDist = farDist;
    return finalized;
}

/// Fails the current test and returns false when `result` holds an error instead of a distance.
bool ExpectSuccess(const service::image_metric_manager::DistanceCalculationResult &result)
{
    if (!result.has_value())
    {
        ADD_FAILURE() << "Expected a visibility distance but got error: " << result.error().what();
        return false;
    }

    return true;
}
} // namespace

TEST(LinearDistanceCalculator, DefaultCutoffMatchesNinetyFivePercentOfRange)
{
    const auto finalized = MakeFinalized(0.0f, 100.0f);
    const LinearDistanceCalculator calculator{finalized};

    const auto result = calculator();

    ASSERT_TRUE(ExpectSuccess(result));
    ASSERT_TRUE(result->simpleDistance.has_value());
    EXPECT_NEAR(result->simpleDistance.value(), 95.0, kDistanceTolerance);
    EXPECT_FLOAT_EQ(result->cutoffPerceptionPercentage, 0.95f);
    EXPECT_FALSE(result->rayMetrics.has_value());
}

TEST(LinearDistanceCalculator, CustomCutoffInterpolatesBetweenNearAndFar)
{
    const auto finalized = MakeFinalized(10.0f, 30.0f);
    const LinearDistanceCalculator calculator{finalized, 0.25f};

    const auto result = calculator();

    ASSERT_TRUE(ExpectSuccess(result));
    ASSERT_TRUE(result->simpleDistance.has_value());
    EXPECT_NEAR(result->simpleDistance.value(), 15.0, kDistanceTolerance);
    EXPECT_FLOAT_EQ(result->cutoffPerceptionPercentage, 0.25f);
    EXPECT_FALSE(result->rayMetrics.has_value());
}

TEST(LinearDistanceCalculator, NegativeNearDistanceIsHandled)
{
    const auto finalized = MakeFinalized(-10.0f, 10.0f);
    const LinearDistanceCalculator calculator{finalized, 0.5f};

    const auto result = calculator();

    ASSERT_TRUE(ExpectSuccess(result));
    ASSERT_TRUE(result->simpleDistance.has_value());
    EXPECT_NEAR(result->simpleDistance.value(), 0.0, kDistanceTolerance);
}

TEST(LinearDistanceCalculator, ZeroLengthRangeReturnsTheNearDistance)
{
    const auto finalized = MakeFinalized(42.0f, 42.0f);
    const LinearDistanceCalculator calculator{finalized};

    const auto result = calculator();

    ASSERT_TRUE(ExpectSuccess(result));
    ASSERT_TRUE(result->simpleDistance.has_value());
    EXPECT_NEAR(result->simpleDistance.value(), 42.0, kDistanceTolerance);
    EXPECT_FLOAT_EQ(result->cutoffPerceptionPercentage, 0.95f);
}

TEST(LinearDistanceCalculator, FarDistanceBelowNearDistanceIsRejected)
{
    const auto finalized = MakeFinalized(10.0f, 5.0f);
    const LinearDistanceCalculator calculator{finalized};

    const auto result = calculator();

    ASSERT_FALSE(result.has_value());
    EXPECT_NE(std::string_view{result.error().what()}.find("far distance"), std::string_view::npos);
}

TEST(LinearDistanceCalculator, CutoffOutsideOpenUnitIntervalIsRejected)
{
    const auto finalized = MakeFinalized(0.0f, 100.0f);

    for (const float cutoff : {-0.1f, 0.0f, 1.0f, 1.1f})
    {
        SCOPED_TRACE(testing::Message() << "cutoffPerceptionPercentage=" << cutoff);
        const LinearDistanceCalculator calculator{finalized, cutoff};

        const auto result = calculator();

        ASSERT_FALSE(result.has_value());
        EXPECT_NE(std::string_view{result.error().what()}.find("cutoff perception percentage"), std::string_view::npos);
    }
}

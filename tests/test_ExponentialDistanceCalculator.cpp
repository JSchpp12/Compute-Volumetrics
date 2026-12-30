#include "service/detail/image_metric_manager/ExponentialDistanceCalculator.hpp"

#include <star_volume/util/to_shader/FinalizedInfo.hpp>

#include <gtest/gtest.h>

#include <string>
#include <string_view>

namespace
{
using service::image_metric_manager::ExponentialDistanceCalculator;

constexpr double kDistanceTolerance = 1.0e-4;

star::volume::to_shader::FinalizedInfo MakeFinalized(const float density)
{
    star::volume::to_shader::FinalizedInfo finalized{};
    finalized.expFog_density = density;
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

TEST(ExponentialDistanceCalculator, DefaultCutoffUsesNinetyFivePercentOfContrast)
{
    // -ln(1 - 0.95) / 1.0
    const auto finalized = MakeFinalized(1.0f);
    const ExponentialDistanceCalculator calculator{finalized};

    const auto result = calculator();

    ASSERT_TRUE(ExpectSuccess(result));
    ASSERT_TRUE(result->simpleDistance.has_value());
    EXPECT_NEAR(result->simpleDistance.value(), 2.995732273553991, kDistanceTolerance);
    EXPECT_FLOAT_EQ(result->cutoffPerceptionPercentage, 0.95f);
    EXPECT_FALSE(result->rayMetrics.has_value());
}

TEST(ExponentialDistanceCalculator, CustomCutoffAndDensityAreApplied)
{
    // -ln(1 - 0.5) / 2.0
    const auto finalized = MakeFinalized(2.0f);
    const ExponentialDistanceCalculator calculator{finalized, 0.5f};

    const auto result = calculator();

    ASSERT_TRUE(ExpectSuccess(result));
    ASSERT_TRUE(result->simpleDistance.has_value());
    EXPECT_NEAR(result->simpleDistance.value(), 0.34657359027997264, kDistanceTolerance);
    EXPECT_FLOAT_EQ(result->cutoffPerceptionPercentage, 0.5f);
    EXPECT_FALSE(result->rayMetrics.has_value());
}

TEST(ExponentialDistanceCalculator, HigherDensityProducesShorterDistance)
{
    const auto lowDensity = MakeFinalized(0.5f);
    const auto highDensity = MakeFinalized(2.0f);

    const auto lowDensityResult = ExponentialDistanceCalculator{lowDensity}();
    const auto highDensityResult = ExponentialDistanceCalculator{highDensity}();

    ASSERT_TRUE(ExpectSuccess(lowDensityResult));
    ASSERT_TRUE(ExpectSuccess(highDensityResult));
    ASSERT_TRUE(lowDensityResult->simpleDistance.has_value());
    ASSERT_TRUE(highDensityResult->simpleDistance.has_value());
    EXPECT_GT(lowDensityResult->simpleDistance.value(), highDensityResult->simpleDistance.value());
}

TEST(ExponentialDistanceCalculator, NonPositiveDensityIsRejected)
{
    for (const float density : {-1.0f, 0.0f})
    {
        SCOPED_TRACE(testing::Message() << "expFog_density=" << density);
        const auto finalized = MakeFinalized(density);
        const ExponentialDistanceCalculator calculator{finalized};

        const auto result = calculator();

        ASSERT_FALSE(result.has_value());
        EXPECT_NE(std::string_view{result.error().what()}.find("density"), std::string_view::npos);
    }
}

TEST(ExponentialDistanceCalculator, CutoffOutsideOpenUnitIntervalIsRejected)
{
    const auto finalized = MakeFinalized(1.0f);

    for (const float cutoff : {-0.1f, 0.0f, 1.0f, 1.1f})
    {
        SCOPED_TRACE(testing::Message() << "cutoffPerceptionPercentage=" << cutoff);
        const ExponentialDistanceCalculator calculator{finalized, cutoff};

        const auto result = calculator();

        ASSERT_FALSE(result.has_value());
        EXPECT_NE(std::string_view{result.error().what()}.find("cutoff perception percentage"), std::string_view::npos);
    }
}

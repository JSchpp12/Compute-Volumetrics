#pragma once

#include <cstdint>
#include <optional>

namespace render_system::fog::shader
{
/// @brief Measurement the distance pass writes out. Mirrors DISTANCE_MODE_* in
/// media/shaders/volumeRenderer/volume_distance.comp.
enum class DistanceMode : uint32_t
{
    Meters = 1u << 0u,
    ExtinctionCoefficient = 1u << 1u,
};

/// @brief Specialization constant id of USE_DISTANCE_MODE in volume_distance.comp.
inline constexpr int kUseDistanceModeId = 0;

/// @brief Value USE_DISTANCE_MODE defaults to in volume_distance.comp.
inline constexpr DistanceMode kDefaultUseDistanceMode = DistanceMode::Meters;

/// @brief Overrides for the distance pass's specialization constants. Unset values fall back to the shader defaults.
struct DistanceConstants
{
    std::optional<DistanceMode> useDistanceMode{std::nullopt};
};
} // namespace render_system::fog::shader

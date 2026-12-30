#pragma once

#include <optional>

namespace render_system::fog::shader
{
/// @brief Specialization constant id of USE_TRILINEAR_INTERPOLATION_GRID_LOOKUPS in volume_color.comp.
inline constexpr int kUseTrilinearInterpolationGridLookupsId = 0;

/// @brief Value USE_TRILINEAR_INTERPOLATION_GRID_LOOKUPS defaults to in volume_color.comp.
inline constexpr bool kDefaultUseTrilinearInterpolationGridLookups = false;

/// @brief Overrides for the color march pass's specialization constants. Unset values fall back to the shader
/// defaults.
struct ColorConstants
{
    std::optional<bool> useTrilinearInterpolationGridLookups{std::nullopt};
};
} // namespace render_system::fog::shader

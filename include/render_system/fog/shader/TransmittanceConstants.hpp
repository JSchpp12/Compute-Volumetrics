#pragma once

#include <cstdint>
#include <optional>

namespace render_system::fog::shader
{
/// @brief Overrides for the transmittance precompute pass's specialization constants. Unset values fall back to the
/// shader defaults.
struct TransmittanceConstants
{
    /// How many rays to use per cell when sampling for the transmittance map
    std::optional<uint32_t> numRaySamples{std::nullopt};
    /// How many random texels each transmittance column spans in the shared noise texture.
    std::optional<uint32_t> randTextureBreath{std::nullopt};
};

/// @brief Specialization constant id of NUM_SAMPLES in volume_precomputeLightTransmittance.comp.
inline constexpr int kNumRaySamplesId = 0;

/// @brief Value NUM_SAMPLES defaults to in volume_precomputeLightTransmittance.comp.
inline constexpr uint32_t kNumRaySamples = 1u;

/// @brief Specialization constant id of RAND_TEXTURE_BREATH in volume_precomputeLightTransmittance.comp.
inline constexpr int kRandTextureBreathId = 1;

/// @brief Value RAND_TEXTURE_BREATH defaults to in volume_precomputeLightTransmittance.comp.
inline constexpr uint32_t kRandTextureBreath = 1u;
} // namespace render_system::fog::shader

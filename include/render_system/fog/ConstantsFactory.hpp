#pragma once

#include "render_system/fog/shader/ColorConstants.hpp"
#include "render_system/fog/shader/DistanceConstants.hpp"
#include "render_system/fog/shader/TransmittanceConstants.hpp"

#include <star_common/Handle.hpp>
#include <starlight/wrappers/graphics/StarPipelineConstants.hpp>

namespace star::command::pipeline
{
class CreatePipeline;
}

namespace render_system::fog
{
/// @brief Builds the specialization constants for the transmittance precompute pipeline. The constant ids and defaults
/// live in the shader's constants header; unset overrides fall back to those defaults.
star::StarPipelineConstants MakePrecomputeTransmittanceConstants(const shader::TransmittanceConstants &overrides);

/// @brief Writes a debug log entry describing the values a transmittance precompute pipeline will be built with.
/// Defaulted values are resolved here so the log reflects what pipeline is used and under what conditions.
void LogDetails(const shader::TransmittanceConstants &constants);

/// @brief Populates `cmd` with the specialization constants for the color march pass (volume_color.comp). The constant
/// ids and defaults live in the shader's constants header; unset overrides fall back to those defaults.
/// @param cmd The CreatePipeline command to populate with pipeline constants.
void GetPipelineConstantsForColorMarch(star::command::pipeline::CreatePipeline &cmd,
                                       const shader::ColorConstants &overrideDefaults);

/// @brief Populates `cmd` with the specialization constants for the distance pass (volume_distance.comp). The constant
/// ids and defaults live in the shader's constants header; unset overrides fall back to those defaults.
/// @param cmd The CreatePipeline command to populate with pipeline constants.
void GetPipelineConstantsForDistanceMarch(star::command::pipeline::CreatePipeline &cmd,
                                          const shader::DistanceConstants &overrideDefaults);
} // namespace render_system::fog
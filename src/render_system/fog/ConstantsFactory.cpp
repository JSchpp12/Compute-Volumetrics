#include "render_system/fog/ConstantsFactory.hpp"

#include "render_system/fog/shader/ColorConstants.hpp"
#include "render_system/fog/shader/DistanceConstants.hpp"
#include "render_system/fog/shader/TransmittanceConstants.hpp"

#include <starlight/command/pipeline/CreatePipeline.hpp>
#include <starlight/core/logging/LoggingFactory.hpp>
#include <starlight/enums/Enums.hpp>
#include <starlight/wrappers/graphics/StarPipelineConstants.hpp>

#include <optional>
#include <sstream>

namespace render_system::fog
{
template <typename T>
static void AddConstantOrDefault(star::StarPipelineConstants &constants, int id, const std::optional<T> &overrideValue,
                                 const T &defaultValue)
{
    constants.addConstant(id, overrideValue.value_or(defaultValue));
}

star::StarPipelineConstants MakePrecomputeTransmittanceConstants(const shader::TransmittanceConstants &overrides)
{
    star::StarPipelineConstants pipelineConstants{};

    AddConstantOrDefault(pipelineConstants, shader::kNumRaySamplesId, overrides.numRaySamples, shader::kNumRaySamples);
    AddConstantOrDefault(pipelineConstants, shader::kRandTextureBreathId, overrides.randTextureBreath,
                         shader::kRandTextureBreath);

    return pipelineConstants;
}

void LogDetails(const shader::TransmittanceConstants &constants)
{
    std::ostringstream oss;
    oss << "Transmittance precompute constants:" << std::endl;
    oss << "\tnumRaySamples: " << constants.numRaySamples.value_or(shader::kNumRaySamples);
    if (!constants.numRaySamples.has_value())
    {
        oss << " (default)";
    }
    oss << std::endl;
    oss << "\trandTextureBreath: " << constants.randTextureBreath.value_or(shader::kRandTextureBreath);
    if (!constants.randTextureBreath.has_value())
    {
        oss << " (default)";
    }
    oss << std::endl;

    star::core::logging::debug(oss.str());
}

void GetPipelineConstantsForColorMarch(star::command::pipeline::CreatePipeline &cmd,
                                       const shader::ColorConstants &overrideDefaults)
{
    star::StarPipelineConstants pipelineConstants{};
    AddConstantOrDefault(pipelineConstants, shader::kUseTrilinearInterpolationGridLookupsId,
                         overrideDefaults.useTrilinearInterpolationGridLookups,
                         shader::kDefaultUseTrilinearInterpolationGridLookups);

    cmd.setPipelineConstantForStage(star::Shader_Stage::compute, std::move(pipelineConstants));
}

void GetPipelineConstantsForDistanceMarch(star::command::pipeline::CreatePipeline &cmd,
                                          const shader::DistanceConstants &overrideDefaults)
{
    star::StarPipelineConstants pipelineConstants{};
    AddConstantOrDefault(pipelineConstants, shader::kUseDistanceModeId, overrideDefaults.useDistanceMode,
                         shader::kDefaultUseDistanceMode);

    cmd.setPipelineConstantForStage(star::Shader_Stage::compute, std::move(pipelineConstants));
}
} // namespace render_system::fog

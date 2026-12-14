#include "Volume.hpp"

#include "ConfigFile.hpp"
#include "FogData.hpp"
#include "LevelSetData.hpp"
#include "ManagerRenderResource.hpp"
#include "TransferRequest_IndicesInfo.hpp"
#include "TransferRequest_VertInfo.hpp"
#include "VolumeFile.hpp"
#include "render_system/fog/TransmittanceMapConfig.hpp"
#include "render_system/fog/const/PipelineVariantNames.hpp"

#include <starlight/core/Exceptions.hpp>
#include <starlight/core/device/managers/GraphicsContainer.hpp>
#include <starlight/core/device/managers/Material.hpp>
#include <starlight/core/helper/queue/QueueHelpers.hpp>
#include <starlight/core/logging/LoggingFactory.hpp>
#include <starlight/material/MaterialProvider.hpp>
#include <starlight/virtual/StarScene.hpp>

#include <cassert>

static std::vector<std::unique_ptr<star::IMaterialProvider>> MakeScreenMaterialProviders()
{
    std::vector<std::unique_ptr<star::IMaterialProvider>> providers;
    providers.push_back(std::make_unique<star::MaterialProvider>(std::make_unique<ScreenMaterial>()));
    return providers;
}

Volume::Volume(star::core::device::DeviceContext &context, std::string vdbFilePath, const size_t &numFramesInFlight,
               std::shared_ptr<star::StarCamera> camera, const uint32_t &screenWidth, const uint32_t &screenHeight,
               std::shared_ptr<star::core::renderer::FrameData> frameData, star::ShaderResolver &shaderResolver)
    : star::StarObject(MakeScreenMaterialProviders()), camera(camera), screenDimensions(screenWidth, screenHeight)
{
    m_vertexShaderHandle = shaderResolver.resolve(star::Shader_Stage::vertex);
    m_fragmentShaderHandle = shaderResolver.resolve(star::Shader_Stage::fragment);

    initVolume(context, std::move(vdbFilePath), std::move(frameData));
}

void Volume::setActiveVariant(Fog::Type fogType, uint32_t variantIndex)
{
    VolumeRenderPhase *phase = this->getVolumePhase();
    phase->setActiveVariant(fogType, variantIndex);

    star::core::logging::debug("Active fog pipeline variant set to index ", phase->getActiveVariant(fogType),
                               " for fog type '", Fog::TypeToString(fogType), "' (requested index ", variantIndex, ")");
}

void Volume::setTransmittanceVariant(std::string_view name)
{
    VolumeRenderPhase *phase = this->getVolumePhase();
    phase->setTransmittanceVariant(name);

    const std::optional<uint32_t> activeIndex = phase->activeTransmittanceVariantIndex();
    if (activeIndex.has_value())
    {
        star::core::logging::debug("Active transmittance variant set to index ", *activeIndex, " (name: '",
                                   phase->activeTransmittanceVariant(), "'); requested by name '", name, "'");
    }
    else
    {
        star::core::logging::debug("Transmittance variant request for name '", name,
                                   "' did not change the active variant");
    }
}

void Volume::setTransmittanceVariant(uint32_t variantIndex)
{
    VolumeRenderPhase *phase = this->getVolumePhase();
    phase->setTransmittanceVariant(variantIndex);

    const std::optional<uint32_t> activeIndex = phase->activeTransmittanceVariantIndex();
    if (activeIndex.has_value())
    {
        star::core::logging::debug("Active transmittance variant set to index ", *activeIndex, " (name: '",
                                   phase->activeTransmittanceVariant(), "'); requested index ", variantIndex);
    }
    else
    {
        star::core::logging::debug("Transmittance variant request for index ", variantIndex,
                                   " did not change the active variant");
    }
}

void Volume::loadModel(star::core::device::DeviceContext &context, const std::string &filePath)
{
    VolumeDirectoryProcessor contentProcessor(filePath,
                                              star::ConfigFile::getSetting(star::Config_Settings::tmp_directory));
    contentProcessor.init();
    auto firstFile = contentProcessor.getProcessedFiles().front().getDataFilePath();
    auto fileData = LevelSetData(firstFile.string(), openvdb::GridClass::GRID_FOG_VOLUME);
    fileData.prep();
    const auto aabb = fileData.getAABB();

    this->aabbBounds[0] = glm::vec4(aabb[0], 1.0f);
    this->aabbBounds[1] = glm::vec4(aabb[1], 1.0f);

    const auto worldAabb = fileData.getWorldAABB();
    this->gridWorldAABB[0] = glm::vec4(worldAabb[0], 1.0f);
    this->gridWorldAABB[1] = glm::vec4(worldAabb[1], 1.0f);
}

void Volume::convertToFog(openvdb::FloatGrid::Ptr &grid)
{
    const float outside = grid->background();
    const float width = 2.0f * outside;

    // Visit and update all of the grid's active values, which correspond to
    // voxels on the narrow band.
    for (openvdb::FloatGrid::ValueOnIter iter = grid->beginValueOn(); iter; ++iter)
    {
        float dist = iter.getValue();
        iter.setValue((outside - dist) / width);
    }

    // Visit all of the grid's inactive tile and voxel values and update the
    // values that correspond to the interior region.
    for (openvdb::FloatGrid::ValueOffIter iter = grid->beginValueOff(); iter; ++iter)
    {
        if (iter.getValue() < 0.0)
        {
            iter.setValue(1.0);
            iter.setValueOff();
        }
    }
    // Set exterior voxels to 0.
    openvdb::tools::changeBackground(grid->tree(), 0.0f);

    grid->setGridClass(openvdb::GridClass::GRID_FOG_VOLUME);
}

void Volume::recordPreRenderPassCommands(vk::CommandBuffer commandBuffer,
                                         const star::common::FrameTracker &frameTracker, uint64_t frameIndex,
                                         const star::core::graphics::RecordingSubmissionInfo *recordingInfo)
{
    (void)recordingInfo;

    const uint8_t frameInFlightIndex = frameTracker.getCurrent().getFrameInFlightIndex();
    vk::Image cImage = this->getVolumePhase()->computeWriteToImage(frameInFlightIndex);
    vk::ImageMemoryBarrier2 imgBarriers[1]{vk::ImageMemoryBarrier2()
                                               .setImage(std::move(cImage))
                                               .setOldLayout(vk::ImageLayout::eGeneral)
                                               .setNewLayout(vk::ImageLayout::eShaderReadOnlyOptimal)
                                               .setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
                                               .setSrcAccessMask(vk::AccessFlagBits2::eNone)
                                               .setDstStageMask(vk::PipelineStageFlagBits2::eFragmentShader)
                                               .setDstAccessMask(vk::AccessFlagBits2::eShaderRead)
                                               .setSrcQueueFamilyIndex(this->computeQueueFamily)
                                               .setDstQueueFamilyIndex(this->graphicsQueueFamily)
                                               .setSubresourceRange(vk::ImageSubresourceRange()
                                                                        .setAspectMask(vk::ImageAspectFlagBits::eColor)
                                                                        .setBaseMipLevel(0)
                                                                        .setLevelCount(1)
                                                                        .setBaseArrayLayer(0)
                                                                        .setLayerCount(1))};

    commandBuffer.pipelineBarrier2(
        vk::DependencyInfo().setPImageMemoryBarriers(imgBarriers).setImageMemoryBarrierCount(1));
}

void Volume::recordPostRenderPassCommands(vk::CommandBuffer commandBuffer, int frameInFlightIndex)
{
    vk::Image cImage = this->getVolumePhase()->computeWriteToImage(static_cast<size_t>(frameInFlightIndex));
    vk::ImageMemoryBarrier2 imgBarrier[1]{vk::ImageMemoryBarrier2()
                                              .setImage(cImage)
                                              .setSubresourceRange(vk::ImageSubresourceRange()
                                                                       .setAspectMask(vk::ImageAspectFlagBits::eColor)
                                                                       .setBaseArrayLayer(0)
                                                                       .setLayerCount(vk::RemainingArrayLayers)
                                                                       .setBaseMipLevel(0)
                                                                       .setLevelCount(vk::RemainingMipLevels))
                                              .setSrcStageMask(vk::PipelineStageFlagBits2::eFragmentShader)
                                              .setSrcAccessMask(vk::AccessFlagBits2::eShaderRead)
                                              .setDstStageMask(vk::PipelineStageFlagBits2::eNone)
                                              .setDstAccessMask(vk::AccessFlagBits2::eNone)
                                              .setOldLayout(vk::ImageLayout::eShaderReadOnlyOptimal)
                                              .setNewLayout(vk::ImageLayout::eGeneral)
                                              .setSrcQueueFamilyIndex(this->graphicsQueueFamily)
                                              .setDstQueueFamilyIndex(this->computeQueueFamily)};

    commandBuffer.pipelineBarrier2(
        vk::DependencyInfo().setPImageMemoryBarriers(imgBarrier).setImageMemoryBarrierCount(1));
}

void Volume::prepRender(star::core::device::DeviceContext &context, star::Handle commandBuffer)
{
    // Resolve the queue families before the base runs: StarObject::prepRender -> prepStarObject -> Volume::loadMeshes
    // builds the vertex/index transfer requests with graphicsQueueFamily, so leaving it at the default 0 would bake
    // the wrong sharing mode when the graphics family is not 0.
    RecordQueueFamilyInfo(context, this->computeQueueFamily, this->graphicsQueueFamily);

    // Create the screen material first; the base populates m_materialHandles.
    star::StarObject::prepRender(context, commandBuffer);

    // the volume render phase is already built by the scene before this runs
    // (the volume provider is added before the finalization provider), so bind
    // the phase's compute write images onto the screen-space quad's material.
    VolumeRenderPhase *phase = this->getVolumePhase();
    assert(phase != nullptr && "volume render phase was not built before Volume::prepRender");

    auto &materialManager = context.getGraphicsManagers().materialManager;
    auto *screenMaterial = dynamic_cast<ScreenMaterial *>(materialManager.getMaterial(m_materialHandles[0]));
    assert(screenMaterial != nullptr && "Volume expects a ScreenMaterial");
    screenMaterial->setComputeWriteToImages(phase->getRenderToImages());
}

void Volume::cleanupRender(star::core::device::DeviceContext &context)
{
    // the volume render phase is torn down by the scene (m_phases).
    star::StarObject::cleanupRender(context);
}

bool Volume::isRenderReady(star::core::device::DeviceContext &context)
{
    return star::StarObject::isRenderReady(context) && this->getVolumePhase()->isRenderReady(context);
}

VolumeRenderPhase *Volume::getVolumePhase()
{
    return static_cast<VolumeRenderPhase *>(m_scene->getPhase(m_volumePhaseHandle));
}
const VolumeRenderPhase *Volume::getVolumePhase() const
{
    return static_cast<const VolumeRenderPhase *>(m_scene->getPhase(m_volumePhaseHandle));
}

/// @brief The variance control system defaults to the first provided variant when rendering. For headless runs, make
/// sure the highest quality is first in the list as it cannot be changed later.
inline static std::vector<render_system::fog::TransmittanceVariant> GetDefaultTransmittanceVariants()
{
    return {
        {render_system::fog::variant_names::transmittance::High, 8u},
        {render_system::fog::variant_names::transmittance::Low, 1u},
    };
}

void Volume::initVolume(star::core::device::DeviceContext &context, std::string vdbFilePath,
                        std::shared_ptr<star::core::renderer::FrameData> frameData)
{
    loadModel(context, vdbFilePath);

    // make the
    this->m_phaseProvider = std::make_unique<VolumeRenderPhaseProvider>(
        render_system::fog::FogRenderResourceFactory{
            render_system::fog::policies::TransmittanceResourceResolutionPolicy::Builder()
                .setMainWorldCamera(*camera)
                .setShadowCastLightDir(glm::vec3{0, -1, 0})
                .setTransmittanceMapResolution(render_system::fog::kTransmittanceMapResolution)
                .setTransmittanceVariants({GetDefaultTransmittanceVariants()})
                .build()},
        &m_instanceInfo.getControllerModel(), &m_instanceInfo.getControllerNormal(), std::move(frameData),
        star::Handle{}, std::move(vdbFilePath), this->camera, this->aabbBounds);
}

void Volume::updateGridTransforms()
{
    openvdb::FloatGrid::Ptr newGrid = this->grid->copy();
    newGrid->setTransform(this->grid->transformPtr());
    openvdb::Mat4R transform = getTransform(getInstance().getDisplayMatrix());

    openvdb::tools::GridTransformer transformer(transform);

    transformer.transformGrid<openvdb::tools::BoxSampler, openvdb::FloatGrid>(*this->grid, *newGrid);

    this->grid = newGrid;
    this->grid->pruneGrid();
}

float Volume::calcExp(const float &stepSize, const float &sigma)
{
    return std::exp(-stepSize * sigma);
}

float Volume::henyeyGreensteinPhase(const glm::vec3 &viewDirection, const glm::vec3 &lightDirection,
                                    const float &gValue)
{
    float cosTheta = glm::dot(viewDirection, lightDirection);
    float denom = std::pow(1 + gValue * gValue - 2.0f * gValue * cosTheta, 1.5f);
    return 1.0f / (4.0f * glm::pi<float>()) * (1.0f - gValue * gValue) / denom;
}

std::vector<star::StarMesh> Volume::loadMeshes(star::core::device::DeviceContext &context)
{
    std::vector<star::StarMesh> meshes;

    std::vector<star::Vertex> verts{star::Vertex{glm::vec3{-1.0f, -1.0f, 0.0f}, // position
                                                 glm::vec3{0.0f, 1.0f, 0.0f},   // normal - posy
                                                 glm::vec3{0.0f, 1.0f, 0.0f},   // color
                                                 glm::vec2{0.0f, 0.0f}},
                                    star::Vertex{glm::vec3{1.0f, -1.0f, 0.0f}, // position
                                                 glm::vec3{0.0f, 1.0f, 0.0f},  // normal - posy
                                                 glm::vec3{0.0f, 1.0f, 0.0f},  // color
                                                 glm::vec2{1.0f, 0.0f}},
                                    star::Vertex{glm::vec3{1.0f, 1.0f, 0.0f}, // position
                                                 glm::vec3{0.0f, 1.0f, 0.0f}, // normal - posy
                                                 glm::vec3{1.0f, 0.0f, 0.0f}, // color
                                                 glm::vec2{1.0f, 1.0f}},
                                    star::Vertex{glm::vec3{-1.0f, 1.0f, 0.0f}, // position
                                                 glm::vec3{0.0f, 1.0f, 0.0f},  // normal - posy
                                                 glm::vec3{0.0f, 1.0f, 0.0f},  // color
                                                 glm::vec2{0.0f, 1.0f}}};

    std::vector<uint32_t> inds{0, 3, 2, 0, 2, 1};

    star::Handle vertBuffer = star::ManagerRenderResource::addRequest(
        context.getDeviceID(), std::make_unique<star::TransferRequest::VertInfo<>>(this->graphicsQueueFamily, verts));

    star::Handle indBuffer = star::ManagerRenderResource::addRequest(
        context.getDeviceID(), std::make_unique<star::TransferRequest::IndicesInfo>(this->graphicsQueueFamily, inds));

    return {star::StarMesh{vertBuffer, indBuffer, verts, inds, m_materialHandles.at(0), this->aabbBounds[0],
                           this->aabbBounds[1], false}};
}

openvdb::Mat4R Volume::getTransform(const glm::mat4 &objectDisplayMat)
{
    std::unique_ptr<float> rawData = std::unique_ptr<float>(new float[16]);

    for (int i = 0; i < 4; i++)
    {
        for (int j = 0; j < 4; j++)
        {
            rawData.get()[(i * 4) + j] = objectDisplayMat[j][i];
        }
    }

    return openvdb::Mat4R(rawData.get());
}

void Volume::RecordQueueFamilyInfo(star::core::device::DeviceContext &device, uint32_t &computeQueueFamilyIndex,
                                   uint32_t &graphicsQueueFamilyIndex)
{
    {
        const auto *cQueue = star::core::helper::GetEngineDefaultQueue(
            device.getEventBus(), device.getGraphicsManagers().queueManager, star::Queue_Type::Tcompute);
        if (cQueue == nullptr)
        {
            STAR_THROW("Failed to acquire default compute queue from context");
        }

        computeQueueFamilyIndex = cQueue->getParentQueueFamilyIndex();
    }

    {
        const auto *gQueue = star::core::helper::GetEngineDefaultQueue(
            device.getEventBus(), device.getGraphicsManagers().queueManager, star::Queue_Type::Tgraphics);

        if (gQueue == nullptr)
        {
            STAR_THROW("Failed to acquire default graphics queue from context");
        }

        graphicsQueueFamilyIndex = gQueue->getParentQueueFamilyIndex();
    }
}
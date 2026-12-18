#include "renderer/VolumeRenderPhase.hpp"

#include "AABBTransfer.hpp"
#include "Allocator.hpp"
#include "CameraInfo.hpp"
#include "ConfigFile.hpp"
#include "DataRoles.hpp"
#include "RandomValueTexture.hpp"
#include "core/device/managers/Buffer.hpp"
#include "core/device/managers/DescriptorPool.hpp"
#include "core/device/managers/Image.hpp"
#include "core/renderer/DescriptorRecipe.hpp"
#include "render_system/fog/ConstantsFactory.hpp"
#include "render_system/fog/DataRoles.hpp"
#include "render_system/fog/PipelineVariant.hpp"
#include "render_system/fog/PipelineVariantSet.hpp"
#include "render_system/fog/ShaderFactory.hpp"
#include "render_system/fog/TransmittanceMapConfig.hpp"
#include "render_system/fog/util/CreateBuffers.hpp"
#include "renderer/volume/ComputePipelineLayout.hpp"
#include "renderer/volume/ContainerRenderResourceData.hpp"
#include "renderer/volume/VolumeFrameRoles.hpp"
#include "renderer/volume/VolumePipelineRecipe.hpp"

#include <star_terrain/rendering/DataRoles.hpp>
#include <star_terrain/rendering/TerrainShadowRenderPhase.hpp>
#include <star_volume/data/FogData.hpp>
#include <star_volume/io/VolumeFile.hpp>
#include <star_volume/material/VolumeDataMaterial.hpp>
#include <star_volume/transfer/VDBTransfer.hpp>

#include <starlight/command/command_order/DeclarePass.hpp>
#include <starlight/command/command_order/GetPassInfo.hpp>
#include <starlight/command/transfer/SubmitBufferTransfer.hpp>
#include <starlight/command/transfer/SubmitTextureTransfer.hpp>
#include <starlight/core/Exceptions.hpp>
#include <starlight/core/device/DeviceContext.hpp>
#include <starlight/core/device/managers/GraphicsContainer.hpp>
#include <starlight/core/device/managers/Material.hpp>
#include <starlight/core/device/managers/Pipeline.hpp>
#include <starlight/core/device/managers/Semaphore.hpp>
#include <starlight/core/device/system/event/ManagerRequest.hpp>
#include <starlight/core/helper/queue/QueueHelpers.hpp>
#include <starlight/core/helper/render_phase/RenderPhaseHelpers.hpp>
#include <starlight/core/logging/LoggingFactory.hpp>
#include <starlight/enums/Enums.hpp>
#include <starlight/event/DescriptorPoolReady.hpp>
#include <starlight/maker/buffer/MakeBuffer.hpp>
#include <starlight/maker/texture/MakeTexture.hpp>
#include <starlight/material/MaterialProvider.hpp>
#include <starlight/wrappers/graphics/policies/SubmitDescriptorRequestsPolicy.hpp>

#include <star_common/FrameTracker.hpp>
#include <star_common/HandleTypeRegistry.hpp>

#include <cassert>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

static star::Handle ResolveFrameDataHandle(const star::core::renderer::FrameData &frameData, const star::Handle &role,
                                           uint8_t frameInFlight)
{
    const auto *resource = frameData.resource(role);
    assert(resource != nullptr && "FrameData role was not registered");

    if (const auto *driven = std::get_if<star::core::renderer::FrameData::DrivenBuffer>(resource))
        return driven->controller->getHandle(frameInFlight);
    if (const auto *borrowed = std::get_if<star::core::renderer::FrameData::BorrowedBuffer>(resource))
        return borrowed->controller->getHandle(frameInFlight);
    if (const auto *buffer = std::get_if<star::core::renderer::FrameData::BufferHandle>(resource))
        return buffer->handleFor(frameInFlight);

    return std::get<star::core::renderer::FrameData::TextureHandle>(*resource).handleFor(frameInFlight);
}

static std::optional<star::command_order::get_pass_info::GatheredPassInfo> GetTransferNeighborInfo(
    const star::core::CommandBus &cmdBus, const star::Handle &commandBuffer,
    const std::optional<star::Handle> &transferNeighborHandle)
{
    if (!transferNeighborHandle.has_value())
        return std::nullopt;

    std::optional<star::command_order::get_pass_info::GatheredPassInfo> transferNeighborInfo{std::nullopt};

    auto getCmd = star::command_order::GetPassInfo(commandBuffer);
    cmdBus.submit(getCmd);

    // command deps
    const star::command_order::get_pass_info::GatheredPassInfo &ele = getCmd.getReply().get();

    if (ele.edges != nullptr)
    {
        for (const auto &edge : *ele.edges)
        {
            if (edge.producer == commandBuffer && edge.consumer == *transferNeighborHandle)
            {
                auto nGetCmd = star::command_order::GetPassInfo(edge.consumer);
                cmdBus.submit(nGetCmd);

                transferNeighborInfo = nGetCmd.getReply().get();

                break;
            }
        }
    }

    return transferNeighborInfo;
}

static std::vector<star::Handle> CreateComputeWriteToImages(star::core::device::DeviceContext &context,
                                                            const vk::Extent2D &screenSize, const size_t &numToCreate)
{
    std::vector<star::Handle> handles(numToCreate);

    auto builder =
        star::maker::texture::MakeTexture(context.getDevice())
            .setCreateInfo(star::Allocator::AllocationBuilder()
                               .setFlags(VmaAllocationCreateFlagBits::VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT)
                               .setUsage(VMA_MEMORY_USAGE_AUTO)
                               .build(),
                           vk::ImageCreateInfo()
                               .setExtent(vk::Extent3D()
                                              .setWidth(static_cast<uint32_t>(screenSize.width))
                                              .setHeight(static_cast<uint32_t>(screenSize.height))
                                              .setDepth(1))
                               .setSharingMode(vk::SharingMode::eExclusive)
                               .setArrayLayers(1)
                               .setUsage(vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eSampled)
                               .setImageType(vk::ImageType::e2D)
                               .setMipLevels(1)
                               .setTiling(vk::ImageTiling::eOptimal)
                               .setInitialLayout(vk::ImageLayout::eUndefined)
                               .setSamples(vk::SampleCountFlagBits::e1),
                           "VolumeRendererImages")
            .setBaseFormat(vk::Format::eR8G8B8A8Unorm)
            .addViewInfo(vk::ImageViewCreateInfo()
                             .setViewType(vk::ImageViewType::e2D)
                             .setFormat(vk::Format::eR8G8B8A8Unorm)
                             .setSubresourceRange(vk::ImageSubresourceRange()
                                                      .setAspectMask(vk::ImageAspectFlagBits::eColor)
                                                      .setBaseArrayLayer(0)
                                                      .setLayerCount(1)
                                                      .setBaseMipLevel(0)
                                                      .setLevelCount(1)))
            .setSamplerInfo(vk::SamplerCreateInfo()
                                .setAnisotropyEnable(true)
                                .setMaxAnisotropy(star::StarTextures::Texture::SelectAnisotropyLevel(
                                    context.getDevice().getPhysicalDevice().getProperties()))
                                .setMagFilter(star::StarTextures::Texture::SelectTextureFiltering(
                                    context.getDevice().getPhysicalDevice().getProperties()))
                                .setMinFilter(star::StarTextures::Texture::SelectTextureFiltering(
                                    context.getDevice().getPhysicalDevice().getProperties()))
                                .setAddressModeU(vk::SamplerAddressMode::eClampToEdge)
                                .setAddressModeV(vk::SamplerAddressMode::eClampToEdge)
                                .setAddressModeW(vk::SamplerAddressMode::eClampToEdge)
                                .setBorderColor(vk::BorderColor::eIntOpaqueBlack)
                                .setUnnormalizedCoordinates(VK_FALSE)
                                .setCompareEnable(VK_FALSE)
                                .setCompareOp(vk::CompareOp::eAlways)
                                .setMipmapMode(vk::SamplerMipmapMode::eLinear)
                                .setMipLodBias(0.0f)
                                .setMinLod(0.0f)
                                .setMaxLod(0.0f));

    std::vector<star::StarTextures::Texture> madeTextures(numToCreate);
    const auto makeResult = builder.make(madeTextures.data(), numToCreate);
    if (!makeResult)
    {
        STAR_THROW("Failed to create compute write images: " + makeResult.error().detail);
    }
    for (size_t i{0}; i < numToCreate; i++)
    {
        handles[i] =
            context.getImageManager().submit(star::core::device::manager::ImageRequest{std::move(madeTextures[i])});
    }

    return handles;
}

static std::vector<star::Handle> CreateSemaphores(star::common::EventBus &evtBus,
                                                  const star::common::FrameTracker &ft) noexcept
{
    const size_t num = static_cast<size_t>(ft.getSetup().getNumFramesInFlight());

    auto handles = std::vector<star::Handle>(num);
    for (size_t i = 0; i < handles.size(); i++)
    {
        void *r = nullptr;
        evtBus.emit(star::core::device::system::event::ManagerRequest(
            star::common::HandleTypeRegistry::instance().getTypeGuaranteedExist(
                star::core::device::manager::GetSemaphoreEventTypeName),
            star::core::device::manager::SemaphoreRequest{true}, handles[i], &r));

        if (r == nullptr)
        {
            STAR_THROW("Unable to create new semaphore");
        }
    }

    return handles;
}

/// @brief Prepares `outHandles` for the given variant table and returns one pipeline recipe per variant, in table
/// order. Each recipe captures its variant's specialization constants, so adding a variant is a table entry rather
/// than new plumbing.
static std::vector<renderer::volume::VolumePipelineRecipe> MakeVariantPipelineRecipes(
    star::core::device::DeviceContext &context, const std::span<const render_system::fog::PipelineVariant> variants,
    render_system::fog::PipelineVariantSet &outHandles)
{
    std::vector<std::string_view> names;
    names.reserve(variants.size());
    for (const auto &variant : variants)
    {
        names.push_back(variant.name);
    }

    // The handles must exist before the recipes can point at them.
    outHandles.prepare(names);

    std::vector<renderer::volume::VolumePipelineRecipe> recipes;
    recipes.reserve(variants.size());
    for (std::size_t i = 0; i < variants.size(); i++)
    {
        recipes.push_back(renderer::volume::VolumePipelineRecipe{
            .context = &context,
            .shader = variants[i].shader,
            .outHandle = &outHandles.handleAt(i),
            .pipelineConstantsProvider = [constants =
                                              variants[i].constants](star::command::pipeline::CreatePipeline &cmd) {
                cmd.setPipelineConstantForStage(star::Shader_Stage::compute, constants);
            }});
    }

    return recipes;
}

VolumeRenderPhase::Builder &VolumeRenderPhase::Builder::setInstanceManagers(
    star::ManagerController::RenderResource::Buffer *instanceManagerInfo,
    star::ManagerController::RenderResource::Buffer *instanceManagerNormal)
{
    m_instanceManagerInfo = instanceManagerInfo;
    m_instanceManagerNormal = instanceManagerNormal;
    return *this;
}

VolumeRenderPhase::Builder &VolumeRenderPhase::Builder::setFrameData(
    std::shared_ptr<star::core::renderer::FrameData> frameData)
{
    m_frameData = std::move(frameData);
    return *this;
}

VolumeRenderPhase::Builder &VolumeRenderPhase::Builder::setOffscreenPhase(
    star::core::renderer::RenderPhase *offscreenPhase)
{
    m_offscreenPhase = offscreenPhase;
    return *this;
}

VolumeRenderPhase::Builder &VolumeRenderPhase::Builder::setTerrainShadowPhase(
    star::core::renderer::RenderPhase *terrainShadowPhase)
{
    m_terrainShadowPhase = terrainShadowPhase;
    return *this;
}

VolumeRenderPhase::Builder &VolumeRenderPhase::Builder::setVolume(std::string sourceFilePath,
                                                                  std::string volumeDisplayName)
{
    m_sourceFilePath = std::move(sourceFilePath);
    m_volumeDisplayName = std::move(volumeDisplayName);
    return *this;
}

VolumeRenderPhase::Builder &VolumeRenderPhase::Builder::setCamera(std::shared_ptr<star::StarCamera> camera)
{
    m_camera = std::move(camera);
    return *this;
}

VolumeRenderPhase::Builder &VolumeRenderPhase::Builder::setAabbBounds(const std::array<glm::vec4, 2> &aabbBounds)
{
    m_aabbBounds = aabbBounds;
    return *this;
}

VolumeRenderPhase::Builder &VolumeRenderPhase::Builder::setFogType(Fog::Type type)
{
    m_fogType = type;
    return *this;
}

VolumeRenderPhase::Builder &VolumeRenderPhase::Builder::setFogInfo(FogInfo fogInfo)
{
    m_fogInfo = std::move(fogInfo);
    return *this;
}

VolumeRenderPhase::Builder &VolumeRenderPhase::Builder::setTransferNeighborHandle(star::Handle handle)
{
    m_transferNeighborHandle =
        handle.isInitialized() ? std::optional<star::Handle>(std::move(handle)) : std::nullopt;
    return *this;
}

std::unique_ptr<VolumeRenderPhase> VolumeRenderPhase::Builder::build()
{
    auto &c = m_context;
    assert(m_instanceManagerInfo != nullptr && "Instance model buffer must be provided");
    assert(m_instanceManagerNormal != nullptr && "Instance normal buffer must be provided");
    assert(m_frameData != nullptr && "Frame data must be provided");
    assert(m_offscreenPhase != nullptr && "Offscreen phase must be provided");
    assert(m_terrainShadowPhase != nullptr && "Terrain shadow phase must be provided");
    assert(!m_sourceFilePath.empty() && "Volume source file path must be provided");
    assert(!m_volumeDisplayName.empty() && "Volume display name must be provided");
    assert(m_camera != nullptr && "Camera must be provided");

    const uint32_t computeQueueFamilyIndex =
        star::core::helper::GetEngineDefaultQueue(c.getEventBus(), c.getGraphicsManagers().queueManager,
                                                  star::Queue_Type::Tcompute)
            ->getParentQueueFamilyIndex();
    const uint32_t transferQueueFamilyIndex =
        star::core::helper::GetEngineDefaultQueue(c.getEventBus(), c.getGraphicsManagers().queueManager,
                                                  star::Queue_Type::Ttransfer)
            ->getParentQueueFamilyIndex();

    const vk::Extent2D screensize = c.getEngineResolution();
    const uint8_t numFramesInFlight = c.frameTracker().getSetup().getNumFramesInFlight();
    const size_t n = static_cast<size_t>(numFramesInFlight);

    const auto screenRandomTexRole = star::core::renderer::roleHandle("ScRandTex");
    const auto vdbRole = star::core::renderer::roleHandle("Vdb");
    const auto cameraExtraRole = star::core::renderer::roleHandle("CameraExtra");
    const auto activeRayRole = star::core::renderer::roleHandle("ActiveRay");
    const auto depthRole = star::core::renderer::roleHandle("Depth");
    const auto colorRole = star::core::renderer::roleHandle("Color");
    const auto outputRole = star::core::renderer::roleHandle("Output");
    const auto shadowMapRole = star::core::renderer::roleHandle(data_roles::TerrainShadowMap);
    const auto shadowDepthRole = star::core::renderer::roleHandle(data_roles::TerrainShadowDepthRaw);

    const auto dynamicInfo = star::core::renderer::shaderInfoHandle("Dynamic");
    const auto shadowInfo = star::core::renderer::shaderInfoHandle("Shadow");
    const auto depthSceneInfo = star::core::renderer::shaderInfoHandle("DepthScene");
    const auto depthShadowInfo = star::core::renderer::shaderInfoHandle("DepthShadow");

    auto phase = std::unique_ptr<VolumeRenderPhase>(new VolumeRenderPhase());
    phase->m_device = c.getDevice().getVulkanDevice();
    phase->m_cmdBus = &c.getCmdBus();
    phase->m_bufferManager = &c.getBufferManager();
    phase->m_imageManager = &c.getImageManager();
    phase->m_materialManager = &c.getGraphicsManagers().materialManager;
    phase->m_frameData = m_frameData;
    phase->m_cameraRole = star::core::renderer::roleHandle(star::core::renderer::frame_roles::Camera);

    phase->m_offscreenPhase = m_offscreenPhase;
    phase->m_terrainShadowPhase = m_terrainShadowPhase;
    phase->currentFogType = m_fogType;
    phase->m_transferNeighborHandle = m_transferNeighborHandle;

    phase->m_timelineSemaphores = CreateSemaphores(c.getEventBus(), c.frameTracker());

    auto submitter = std::make_shared<star::wrappers::graphics::policies::SubmitDescriptorRequestsPolicy>(
        VolumeRenderPhase::getDescriptorRequests(numFramesInFlight));
    submitter->init(c.getEventBus());

    phase->m_fogController = std::make_shared<FogInfoController>(std::move(m_fogInfo));
    phase->m_volumeFrameData = std::make_shared<star::core::renderer::FrameData>();
    phase->m_volumeFrameData->add(phase->m_fogController,
                                  star::core::renderer::roleHandle(renderer::volume::frame_roles::Fog));
    phase->m_volumeFrameData->add(star::core::renderer::FrameData::BorrowedBuffer{m_instanceManagerInfo},
                                  star::core::renderer::roleHandle(renderer::volume::frame_roles::InstanceModel));
    phase->m_volumeFrameData->add(star::core::renderer::FrameData::BorrowedBuffer{m_instanceManagerNormal},
                                  star::core::renderer::roleHandle(renderer::volume::frame_roles::InstanceNormal));

    const auto transmittanceResources = m_fogResources.createTransmittanceResources(c, *phase->m_volumeFrameData);
    phase->transferQueueFamilyIndex = transferQueueFamilyIndex;

    star::command::transfer::SubmitBufferTransfer cameraInfoTransfer{
        std::make_unique<CameraInfo>(
            m_camera, computeQueueFamilyIndex,
            c.getDevice().getPhysicalDevice().getProperties().limits.minUniformBufferOffsetAlignment),
        star::job::tasks::transfer::TransferPriority::High};
    c.getCmdBus().submit(cameraInfoTransfer);
    phase->cameraShaderInfo = cameraInfoTransfer.getReply().get().buffer;

    const auto tmpDir = std::filesystem::path(star::ConfigFile::getSetting(star::Config_Settings::tmp_directory));
    const auto frontPath =
        star::volume::PrepareVolumeDataFile(std::filesystem::path{m_sourceFilePath}, m_volumeDisplayName, tmpDir);

    star::command::transfer::SubmitBufferTransfer vdbTransfer{
        std::make_unique<star::volume::VDBTransfer>(
            computeQueueFamilyIndex,
            std::make_unique<star::volume::FogData>(frontPath.string(), openvdb::GridClass::GRID_FOG_VOLUME)),
        star::job::tasks::transfer::TransferPriority::High};
    c.getCmdBus().submit(vdbTransfer);
    phase->vdbInfoFog = vdbTransfer.getReply().get().buffer;

    star::command::transfer::SubmitTextureTransfer randomTextureTransfer{
        std::make_unique<RandomValueTexture<4>>(screensize.width, screensize.height, computeQueueFamilyIndex,
                                                c.getDevice().getPhysicalDevice().getProperties())};
    c.getCmdBus().submit(randomTextureTransfer);
    phase->screenSizedRandomTexture = randomTextureTransfer.getReply().get().image;
    {
        phase->computeWriteToImages = CreateComputeWriteToImages(c, screensize, n);
        phase->computeRayDistanceBuffers =
            VolumeRenderPhase::createComputeWriteToBuffers(c, screensize, sizeof(float), "RayDistanceBuffer", n);
        phase->computeRayAtCutoffDistanceBuffers =
            VolumeRenderPhase::createComputeWriteToBuffers(c, screensize, sizeof(uint32_t), "RayScissorBuffer", n);
    }

    phase->m_activeRayStorage.resize(numFramesInFlight);
    for (uint8_t i = 0; i < numFramesInFlight; i++)
    {
        star::command::transfer::SubmitBufferTransfer aabbTransfer{
            std::make_unique<AABBTransfer>(computeQueueFamilyIndex, m_aabbBounds)};
        c.getCmdBus().submit(aabbTransfer);
        phase->aabbInfoBuffers.emplace_back(aabbTransfer.getReply().get().buffer);

        const std::string cstr = std::to_string(i);
        phase->m_activeRayStorage[i] = c.getBufferManager().submit(star::core::device::manager::BufferRequest{
            render_system::fog::CreateActiveRayStorageBuffer(c, "RMEM_" + cstr, c.getEngineResolution())});
    }

    phase->m_volumeFrameData->add(star::core::renderer::FrameData::TextureHandle{phase->screenSizedRandomTexture,
                                                                                 vk::ImageLayout::eGeneral,
                                                                                 RandomValueTexture<4>::SelectFormat()},
                                  screenRandomTexRole);
    phase->m_volumeFrameData->add(star::core::renderer::FrameData::BufferHandle{phase->vdbInfoFog}, vdbRole);
    phase->m_volumeFrameData->add(star::core::renderer::FrameData::BufferHandle{phase->cameraShaderInfo},
                                  cameraExtraRole);
    phase->m_volumeFrameData->add(star::core::renderer::FrameData::BufferHandle{phase->m_activeRayStorage},
                                  activeRayRole);
    phase->m_volumeFrameData->add(star::core::renderer::FrameData::TextureHandle{phase->computeWriteToImages,
                                                                                 vk::ImageLayout::eGeneral,
                                                                                 vk::Format::eR8G8B8A8Unorm},
                                  outputRole);

    auto builder = star::core::renderer::DescriptorRecipe::Builder(
        c.getEventBus(), c, star::event::DescriptorPoolReady::GetUniqueTypeName());
    {
        assert(phase->m_terrainShadowPhase != nullptr && "Terrain shadow phase must be provided");
        auto *shadowPhase = phase->m_terrainShadowPhase;
        phase->m_volumeFrameData->add(
            star::core::renderer::FrameData::TextureHandle{shadowPhase->getRenderTargets().depthHandles(),
                                                           vk::ImageLayout::eShaderReadOnlyOptimal},
            shadowMapRole);

        // Non-compare (raw) sun depth for the transmittance pass's rayInit depth test.
        // Same shadow depth images as shadowMapRole, but with a non-compare sampler for
        // raw reads via texelFetch.
        phase->m_volumeFrameData->add(
            star::core::renderer::FrameData::TextureHandle{
                static_cast<star::terrain::TerrainShadowRenderPhase *>(shadowPhase)->rawDepthHandles(),
                vk::ImageLayout::eShaderReadOnlyOptimal},
            shadowDepthRole);
    }

    {
        phase->m_volumeFrameData->add(
            star::core::renderer::FrameData::TextureHandle{phase->m_offscreenPhase->getRenderTargets().depthHandles(),
                                                           vk::ImageLayout::eShaderReadOnlyOptimal},
            depthRole);
    }
    {
        phase->m_volumeFrameData->add(
            star::core::renderer::FrameData::TextureHandle{phase->m_offscreenPhase->getRenderTargets().colorHandles(),
                                                           vk::ImageLayout::eGeneral, vk::Format::eR8G8B8A8Unorm},
            colorRole);
    }

    phase->m_volumeFrameData->prepRender(c, numFramesInFlight);
    const star::Handle colorMarchShaderHandle =
        render_system::fog::CreateVolumeComputeShader("volume_color.comp", c.getCmdBus());

    // One pipeline per transmittance variant the plan describes; the variant set owns the out handles.
    const std::vector<render_system::fog::PipelineVariant> transmittanceVariants =
        m_fogResources.transmittancePipelineVariants(c.getCmdBus());
    auto transmittancePipelineRecipes =
        MakeVariantPipelineRecipes(c, transmittanceVariants, phase->m_pipelines.transmittance);

    // The VDB material owns pipeline sets 0-1 (set 0 globals, set 1 volume inputs). DescriptorRecipe below builds
    // pipeline sets 2 and 3; set/binding numbers match layout(set = N, binding = M) in the volume shaders.
    builder.setShaderInfoOut(dynamicInfo, &phase->m_dynamicShaderInfo, /*baseSet=*/2)
        .addBinding(phase->m_volumeFrameData, 2, 0, colorRole, vk::DescriptorType::eStorageImage,
                    vk::ShaderStageFlagBits::eCompute)
        .addBinding(phase->m_volumeFrameData, 2, 1, outputRole, vk::DescriptorType::eStorageImage,
                    vk::ShaderStageFlagBits::eCompute)
        .addBinding(phase->m_volumeFrameData, 2, 2, transmittanceResources.mapRole, vk::DescriptorType::eStorageImage,
                    vk::ShaderStageFlagBits::eCompute)
        .setShaderInfoOut(shadowInfo, &phase->m_shadowShaderInfo, /*baseSet=*/2)
        .addBinding(phase->m_volumeFrameData, 2, 0, colorRole, vk::DescriptorType::eStorageImage,
                    vk::ShaderStageFlagBits::eCompute)
        .addBinding(phase->m_volumeFrameData, 2, 1, outputRole, vk::DescriptorType::eStorageImage,
                    vk::ShaderStageFlagBits::eCompute)
        .addBinding(phase->m_volumeFrameData, 2, 2, transmittanceResources.mapRole, vk::DescriptorType::eStorageImage,
                    vk::ShaderStageFlagBits::eCompute)
        .setShaderInfoOut(depthSceneInfo, &phase->m_sceneDepthShaderInfo, /*baseSet=*/3)
        .addBinding(phase->m_volumeFrameData, 3, 0, depthRole, vk::DescriptorType::eCombinedImageSampler,
                    vk::ShaderStageFlagBits::eCompute)
        .addBinding(phase->m_volumeFrameData, 3, 1, shadowMapRole, vk::DescriptorType::eCombinedImageSampler,
                    vk::ShaderStageFlagBits::eCompute)
        .addBinding(phase->m_volumeFrameData, 3, 2, transmittanceResources.mapSampledRole,
                    vk::DescriptorType::eCombinedImageSampler, vk::ShaderStageFlagBits::eCompute)
        .setShaderInfoOut(depthShadowInfo, &phase->m_shadowDepthShaderInfo, /*baseSet=*/3)
        .addBinding(phase->m_volumeFrameData, 3, 0, shadowDepthRole, vk::DescriptorType::eCombinedImageSampler,
                    vk::ShaderStageFlagBits::eCompute)
        .addBinding(phase->m_volumeFrameData, 3, 1, shadowMapRole, vk::DescriptorType::eCombinedImageSampler,
                    vk::ShaderStageFlagBits::eCompute)
        .addBinding(phase->m_volumeFrameData, 3, 2, transmittanceResources.mapSampledRole,
                    vk::DescriptorType::eCombinedImageSampler, vk::ShaderStageFlagBits::eCompute)
        .setOnShaderInfoReady(
            [phasePtr = phase.get(), noiseRole = transmittanceResources.noiseRole, numFrames = numFramesInFlight,
             instanceManagerInfo = m_instanceManagerInfo, instanceManagerNormal = m_instanceManagerNormal,
             recipes =
                 std::vector<renderer::volume::VolumePipelineRecipe>{
                     {.context = &c,
                      .shader = render_system::fog::CreateVolumeComputeShader("volume_debugColorRedActiveRays.comp",
                                                                              c.getCmdBus()),
                      .outHandle = &phase->m_pipelines.fog.nanoBoundingBox.handles[0]},
                     {.context = &c,
                      .shader =
                          render_system::fog::CreateVolumeComputeShader("volume_nanoVDBSurface.comp", c.getCmdBus()),
                      .outHandle = &phase->m_pipelines.fog.nanoSurface.handles[0]},
                     {.context = &c,
                      .shader = colorMarchShaderHandle,
                      .outHandle = &phase->m_pipelines.fog.marched.handles[0],
                      .pipelineConstantsProvider =
                          [](star::command::pipeline::CreatePipeline &cmd) {
                              constexpr render_system::fog::ColorConstants kConstants{
                                  .enableTrilinearInterpolationGridLookups = true};
                              render_system::fog::GetPipelineConstantsForColorMarch(cmd, kConstants);
                          }},
                     {.context = &c,
                      .shader = render_system::fog::CreateVolumeComputeShader("volume_linear.comp", c.getCmdBus()),
                      .outHandle = &phase->m_pipelines.fog.linear.handles[0]},
                     {.context = &c,
                      .shader = render_system::fog::CreateVolumeComputeShader("volume_exp.comp", c.getCmdBus()),
                      .outHandle = &phase->m_pipelines.fog.exponential.handles[0]},
                     {.context = &c,
                      .shader = render_system::fog::CreateVolumeComputeShader("volume_rayInit.comp", c.getCmdBus()),
                      .outHandle = &phase->m_pipelines.init},
                     {.context = &c,
                      .shader = render_system::fog::CreateVolumeComputeShader("volume_calcIndirectDispatch.comp",
                                                                              c.getCmdBus()),
                      .outHandle = &phase->m_pipelines.indirectDispatch},
                 },
             variantRecipes = std::move(transmittancePipelineRecipes)](star::core::device::DeviceContext &ctx) mutable {
                // The default descriptor pool only exists once DescriptorPoolReady has fired, which is the event
                // running this callback. Build the VDB material and its descriptor sets here.
                {
                    const auto *noiseResource = phasePtr->m_volumeFrameData->resource(noiseRole);
                    assert(noiseResource != nullptr && "Transmittance noise resource must be registered in frame data");
                    const auto &noiseTexture = std::get<star::core::renderer::FrameData::TextureHandle>(*noiseResource);

                    const auto shadowFrameData = phasePtr->m_terrainShadowPhase->getFrameData();
                    assert(shadowFrameData != nullptr && "Terrain shadow phase must expose frame data");

                    // The instance managers are owned by the Volume object and normally prepared in its prepRender,
                    // which may run after this phase is built. Prepare them now (Controller::prepRender is
                    // idempotent) so their per-frame handles can be bound into the material.
                    instanceManagerInfo->prepRender(ctx, numFrames);
                    instanceManagerNormal->prepRender(ctx, numFrames);

                    const auto cameraRole = star::core::renderer::roleHandle(star::core::renderer::frame_roles::Camera);
                    const auto lightInfoRole =
                        star::core::renderer::roleHandle(star::core::renderer::frame_roles::LightInfo);
                    const auto lightListRole =
                        star::core::renderer::roleHandle(star::core::renderer::frame_roles::LightList);
                    const auto instanceModelRole =
                        star::core::renderer::roleHandle(renderer::volume::frame_roles::InstanceModel);
                    const auto instanceNormalRole =
                        star::core::renderer::roleHandle(renderer::volume::frame_roles::InstanceNormal);
                    const auto fogRole = star::core::renderer::roleHandle(renderer::volume::frame_roles::Fog);
                    const auto shadowProjectionsRole =
                        star::core::renderer::roleHandle(star::terrain::rendering::data_roles::ShadowLightProjections);

                    star::volume::VolumeDataMaterial::GlobalResources globals;
                    globals.camera.reserve(numFrames);
                    globals.lightInfo.reserve(numFrames);
                    globals.lightList.reserve(numFrames);
                    globals.instanceModel.reserve(numFrames);
                    globals.instanceNormal.reserve(numFrames);
                    globals.fog.reserve(numFrames);
                    globals.shadowLightProjections.reserve(numFrames);
                    for (uint8_t i = 0; i < numFrames; i++)
                    {
                        globals.camera.push_back(phasePtr->m_frameData->getController(cameraRole)->getHandle(i));
                        globals.lightInfo.push_back(phasePtr->m_frameData->getController(lightInfoRole)->getHandle(i));
                        globals.lightList.push_back(phasePtr->m_frameData->getController(lightListRole)->getHandle(i));
                        globals.instanceModel.push_back(
                            phasePtr->m_volumeFrameData->getController(instanceModelRole)->getHandle(i));
                        globals.instanceNormal.push_back(
                            phasePtr->m_volumeFrameData->getController(instanceNormalRole)->getHandle(i));
                        globals.fog.push_back(phasePtr->m_volumeFrameData->getController(fogRole)->getHandle(i));
                        globals.shadowLightProjections.push_back(
                            ResolveFrameDataHandle(*shadowFrameData, shadowProjectionsRole, i));
                    }

                    star::MaterialProvider materialProvider{
                        std::make_unique<star::volume::VolumeDataMaterial>(star::volume::VolumeDataMaterial::Resources{
                            .globals = std::move(globals),
                            .randomTexture = phasePtr->screenSizedRandomTexture,
                            .vdbBuffer = phasePtr->vdbInfoFog,
                            .cameraExtraBuffer = phasePtr->cameraShaderInfo,
                            .activeRayStorage = phasePtr->m_activeRayStorage,
                            .transmittanceNoiseTexture = noiseTexture.handleFor(0),
                            .randomTextureLayout = vk::ImageLayout::eGeneral,
                            .transmittanceNoiseLayout = noiseTexture.layout,
                            .randomTextureViewFormat = RandomValueTexture<4>::SelectFormat(),
                            .transmittanceNoiseViewFormat = noiseTexture.format,
                        })};

                    auto made = materialProvider.make(ctx);
                    phasePtr->m_vdbMaterial = ctx.getGraphicsManagers().materialManager.submit(
                        star::core::device::manager::MaterialRequest{std::move(made.material)});

                    auto *material = dynamic_cast<star::volume::VolumeDataMaterial *>(
                        ctx.getGraphicsManagers().materialManager.getMaterial(phasePtr->m_vdbMaterial));
                    assert(material != nullptr && "VDB material must be registered in the material manager");

                    star::StarDescriptorSetLayout::Builder globalLayoutBuilder;
                    star::volume::VolumeDataMaterial::addGlobalSetLayoutTo(globalLayoutBuilder);
                    star::StarDescriptorSetLayout::Builder volumeLayoutBuilder;
                    star::volume::VolumeDataMaterial::addVolumeSetLayoutTo(volumeLayoutBuilder);
                    std::shared_ptr<star::StarDescriptorSetLayout> globalLayout =
                        globalLayoutBuilder.build(ctx.getDevice());
                    std::shared_ptr<star::StarDescriptorSetLayout> volumeLayout =
                        volumeLayoutBuilder.build(ctx.getDevice());

                    const star::Handle defaultPoolHandle{
                        .type = star::common::HandleTypeRegistry::instance().getTypeGuaranteedExist(
                            star::core::device::manager::GetDescriptorPoolTypeName),
                        .id = 0};
                    auto *defaultPool = ctx.getDescriptorPoolManager().get(defaultPoolHandle)->pool.get();
                    assert(defaultPool != nullptr && "Default descriptor pool must exist");

                    auto materialShaderInfoBuilder =
                        star::StarShaderInfo::Builder(ctx.getDeviceID(), ctx.getDevice(), *defaultPool, numFrames,
                                                      &ctx.getBufferManager(), &ctx.getImageManager());
                    materialShaderInfoBuilder.addSetLayout(std::move(globalLayout));
                    materialShaderInfoBuilder.addSetLayout(std::move(volumeLayout));
                    material->prepRender(ctx, numFrames, materialShaderInfoBuilder, star::Handle{});
                }

                // build all layouts
                renderer::volume::ComputePipelineLayoutRecipe layoutRecipe{
                    .context = &ctx,
                    .shaderInfos = {.staticInfo = {phasePtr->vdbShaderInfo()},
                                    .dynamicInfo = {phasePtr->m_dynamicShaderInfo.get()},
                                    .depthInfo = {phasePtr->m_sceneDepthShaderInfo.get()}},
                    .validationInfos = {{phasePtr->m_shadowShaderInfo.get()},
                                        {phasePtr->m_shadowDepthShaderInfo.get()}},
                    .out = &phasePtr->computePipelineLayout};
                layoutRecipe();

                // apply shared layout across all recipes provided
                const vk::PipelineLayout &layout = *layoutRecipe.out->get();
                for (auto &variantRecipe : variantRecipes)
                {
                    recipes.push_back(std::move(variantRecipe));
                }
                for (auto &recipe : recipes)
                {
                    recipe.layout = &layout;
                    recipe();
                }

                renderer::volume::ContainerRenderResourceData pipelineData{
                    .inputs{.fogController = phasePtr->m_fogController.get(),
                            .aabbInfoBuffers = &phasePtr->aabbInfoBuffers,
                            .offscreenRenderToColors = &phasePtr->m_offscreenPhase->getRenderTargets().colorHandles(),
                            .offscreenRenderToDepths = &phasePtr->m_offscreenPhase->getRenderTargets().depthHandles(),
                            .instanceManagerInfo = phasePtr->m_volumeFrameData->getController(
                                star::core::renderer::roleHandle(renderer::volume::frame_roles::InstanceModel)),
                            .instanceNormalInfo = phasePtr->m_volumeFrameData->getController(
                                star::core::renderer::roleHandle(renderer::volume::frame_roles::InstanceNormal)),
                            .globalInfoBuffers = phasePtr->m_frameData->getController(
                                star::core::renderer::roleHandle(star::core::renderer::frame_roles::Camera)),
                            .globalLightInfo = phasePtr->m_frameData->getController(
                                star::core::renderer::roleHandle(star::core::renderer::frame_roles::LightInfo)),
                            .globalLightList = phasePtr->m_frameData->getController(
                                star::core::renderer::roleHandle(star::core::renderer::frame_roles::LightList)),
                            .cameraShaderInfo = &phasePtr->cameraShaderInfo,
                            .vdbInfoFog = &phasePtr->vdbInfoFog,
                            .randomValueTexture = &phasePtr->screenSizedRandomTexture},
                    .outputs{.computeRayDistBuffers = &phasePtr->computeRayDistanceBuffers,
                             .computeRayAtCutoffBuffer = &phasePtr->computeRayAtCutoffDistanceBuffers}};

                auto *staticShaderInfo = phasePtr->vdbShaderInfo();
                assert(staticShaderInfo != nullptr &&
                       "VDB material shader info must be built before distance pipelines");
                phasePtr->m_distanceComputer.prepRender(ctx, pipelineData, *staticShaderInfo);
            })
        .build();

    phase->m_commandBuffer = c.getManagerCommandBuffer().submit(
        star::core::device::manager::ManagerCommandBuffer::Request{
            .recordBufferCallback = std::bind(&VolumeRenderPhase::recordCommandBuffer, phase.get(),
                                              std::placeholders::_1, std::placeholders::_2, std::placeholders::_3),
            .order = star::Command_Buffer_Order::before_render_pass,
            .orderIndex = star::Command_Buffer_Order_Index::third,
            .type = star::Queue_Type::Tcompute,
            .waitStage = vk::PipelineStageFlagBits::eAllCommands,
            .willBeSubmittedEachFrame = true,
            .recordOnce = false,
            .overrideBufferSubmissionCallback = phase->getSubmissionOverride()},
        numFramesInFlight);

    auto cmd = star::command_order::DeclarePass(phase->m_commandBuffer, computeQueueFamilyIndex);
    c.begin().set(cmd).submit();

    // Subscribe before the cache is built, so any later image insert during build() refreshes the cached pointers.
    phase->m_renderingContext.initListener(c.getEventBus());
    phase->cacheDependentImagePointers(&c.getImageManager());

    const auto &transmittanceMapResolution = m_fogResources.resourcePolicies.transmittance.transmittanceMapResolution;
    phase->m_chunkHandler.prepRender(c, phase->m_commandBuffer,
                                     render_system::fog::FogDispatcher::DispatchContextInfo{
                                         .engineResolution = c.getEngineResolution(),
                                         .tranmittanceTextureResolution = vk::Extent3D()
                                                                              .setWidth(transmittanceMapResolution[0])
                                                                              .setHeight(transmittanceMapResolution[1])
                                                                              .setDepth(transmittanceMapResolution[2])},
                                     phase->isReady);

    return phase;
}

void VolumeRenderPhase::frameUpdate(star::common::IDeviceContext &context)
{
    auto &c = static_cast<star::core::device::DeviceContext &>(context);
    const uint8_t frameInFlightIndex = c.frameTracker().getCurrent().getFrameInFlightIndex();

    if (isRenderReady(c))
    {
        updateDependentData(c, frameInFlightIndex);
        gatherDependentExternalDataOrderingInfo(c, frameInFlightIndex);

        m_distanceComputer.frameUpdate(c);
    }

    updateRenderingContext(c, frameInFlightIndex);
}

bool VolumeRenderPhase::isRenderReady(star::core::device::DeviceContext &context)
{
    if (isReady)
    {
        return true;
    }

    auto &pipelines = context.getPipelineManager();
    const auto ready = [&pipelines](const star::Handle &handle) {
        // Variant slots with no recipe are still default-constructed; nothing can bind them.
        if (handle.isInitialized() && pipelines.get(handle)->isReady())
        {
            return true;
        }
        else
        {
            return false;
        }
    };

    bool allReady =
        ready(m_pipelines.init) && ready(m_pipelines.indirectDispatch) && m_distanceComputer.isReady(context);

    // A switch must never bind an unbuilt pipeline, so every variant in the family has to be ready.
    for (const auto &handle : m_pipelines.transmittance.handles())
    {
        allReady = allReady && ready(handle);
    }

    for (const auto type : {Fog::Type::sMarched, Fog::Type::sLinear, Fog::Type::sExponential,
                            Fog::Type::sNanoBoundingBox, Fog::Type::sNanoSurface})
    {
        for (const auto &handle : m_pipelines.fog.handles(type))
        {
            allReady = allReady && ready(handle);
        }
    }

    if (allReady)
    {
        isReady = true;
    }

    return isReady;
}

void VolumeRenderPhase::recordCommandBuffer(star::StarCommandBuffer &commandBuffer,
                                            const star::common::FrameTracker &frameTracker, const uint64_t &frameIndex)
{
    recordCommands(commandBuffer.buffer(frameTracker.getCurrent().getFrameInFlightIndex()), frameTracker, frameIndex);
}

void VolumeRenderPhase::recordCommands(vk::CommandBuffer &commandBuffer, const star::common::FrameTracker &ft,
                                       const uint64_t &frameIndex)
{
    const size_t ii = static_cast<size_t>(ft.getCurrent().getFrameInFlightIndex());

    auto tNeighbor = GetTransferNeighborInfo(*m_cmdBus, m_commandBuffer, m_transferNeighborHandle);

    const auto *trRes = m_volumeFrameData->resource(
        star::core::renderer::roleHandle(render_system::fog::data_roles::LightTransmittanceMap));
    assert(trRes != nullptr && "Unable to request transmittance info from provided frameData");
    assert(m_imageManager != nullptr && "Image manager must be provided by the phase provider");
    const auto &trTexture = std::get<star::core::renderer::FrameData::TextureHandle>(*trRes);

    render_system::fog::PassInfo tInfo{
        .globalCameraBuffer =
            m_frameData->getController(m_cameraRole)
                    ->willBeUpdatedThisFrame(ft.getCurrent().getGlobalFrameCounter(), ft)
                ? std::make_optional(m_renderingContext.bufferTransferRecords.get(
                      m_frameData->getController(m_cameraRole)->getHandle(ft.getCurrent().getFrameInFlightIndex())))
                : std::nullopt,
        .fogControllerBuffer = m_fogController->willBeUpdatedThisFrame(ft.getCurrent().getGlobalFrameCounter(), ft)
                                   ? std::make_optional(m_renderingContext.bufferTransferRecords.get(
                                         m_fogController->getHandle(ft.getCurrent().getFrameInFlightIndex())))
                                   : std::nullopt,
        .terrainPassInfo =
            {.renderToColor =
                 m_renderingContext.recordDependentImage
                     .get(m_offscreenPhase->getRenderTargets().colorHandles()[ft.getCurrent().getFrameInFlightIndex()])
                     ->getVulkanImage(),
             .renderToDepth =
                 m_renderingContext.recordDependentImage
                     .get(m_offscreenPhase->getRenderTargets().depthHandles()[ft.getCurrent().getFrameInFlightIndex()])
                     ->getVulkanImage(),
             .renderToShadowDepth = (m_terrainShadowPhase != nullptr)
                                        ? m_renderingContext.recordDependentImage
                                              .get(m_terrainShadowPhase->getRenderTargets()
                                                       .depthHandles()[ft.getCurrent().getFrameInFlightIndex()])
                                              ->getVulkanImage()
                                        : VK_NULL_HANDLE},
        .computeWriteToImage = computeWriteToImage(ii),
        .transmittanceMap = m_imageManager->get(trTexture.handleFor(ii))->getTexture()->getVulkanImage(),
        .computeRayAtCutoffDistance =
            computeRayAtCutoffDistanceBuffers[ft.getCurrent().getFrameInFlightIndex()].getVulkanBuffer(),
        .computeRayDistance = computeRayDistanceBuffers[ft.getCurrent().getFrameInFlightIndex()].getVulkanBuffer(),
        .transferWasRunLast = tNeighbor.has_value() ? tNeighbor.value().wasProcessedOnLastFrame->at(
                                                          ft.getCurrent().getFrameInFlightIndex())
                                                    : false,
        .transferWillBeRunThisFrame = tNeighbor.has_value() ? tNeighbor.value().isTriggeredThisFrame : false};
    tInfo.depthPassWillRun = (m_pipeInfo.fogType == Fog::Type::sMarched);

    m_pipeInfo.staticShaderInfo = vdbShaderInfo();
    m_pipeInfo.colorOnlyShaderInfo = m_dynamicShaderInfo.get();
    m_pipeInfo.distanceOnlyShaderInfo = m_distanceComputer.getDynamicShaderInfo();
    m_pipeInfo.transmittanceOnlyShaderInfo = m_shadowShaderInfo.get();
    m_pipeInfo.sceneDepthShaderInfo = m_sceneDepthShaderInfo.get();
    m_pipeInfo.shadowDepthShaderInfo = m_shadowDepthShaderInfo.get();
    const vk::Buffer activeRayBuffer = activeRayStorageBuffer(ii);
    m_pipeInfo.indirectDispatchBuffer = activeRayBuffer;
    m_pipeInfo.layout = *this->computePipelineLayout;
    m_pipeInfo.distanceLayout = m_distanceComputer.getLayout();

    vk::Semaphore workingSemaphore{VK_NULL_HANDLE};
    {
        uint64_t previousSignaledValue{0};
        auto gCmd = star::command_order::GetPassInfo{m_commandBuffer};
        m_cmdBus->submit(gCmd);
        const auto &r = gCmd.getReply().get();
        workingSemaphore = r.signaledSemaphore;
        previousSignaledValue = r.currentSignalValue;

        auto wait = vk::SemaphoreWaitInfo()
                        .setSemaphoreCount(1)
                        .setPSemaphores(&workingSemaphore)
                        .setPValues(&previousSignaledValue)
                        .setSemaphoreCount(1);

        try
        {
            const auto waitResult = m_device.waitSemaphores(wait, UINT64_MAX);
        }
        catch (const std::runtime_error &e)
        {
            STAR_THROW_CAUSE("Failed to wait for seamphores", e);
        }
    }

    render_system::fog::MarchShaderFlags marchFlags =
        m_enableColorDebugCutoff ? render_system::fog::MarchShaderFlags::EnableDebugHighlightCutoffValue
                                 : render_system::fog::MarchShaderFlags::None;
    if (m_enableShadowMapDebug)
        marchFlags |= render_system::fog::MarchShaderFlags::EnableDebugHighlightShadows;
    if (m_enableTransmittanceMapDebug)
        marchFlags |= render_system::fog::MarchShaderFlags::EnableDebugTransmittanceMap;
    if (m_enableForceMarchCalculateTransmittance)
        marchFlags |= render_system::fog::MarchShaderFlags::EnableDebugForceMarchCalculateTransmittance;

    render_system::fog::PrecomputeLightTransmittanceShaderFlags precomputeLightTransmittanceFlags =
        render_system::fog::PrecomputeLightTransmittanceShaderFlags::None;
    if (m_enableTransmittancePrecomputeSetAreasInShadow)
        precomputeLightTransmittanceFlags |=
            render_system::fog::PrecomputeLightTransmittanceShaderFlags::EnableDebugSetAreasInShadow;
    if (m_enableTransmittancePrecomputeDisableAabbRayTest)
        precomputeLightTransmittanceFlags |=
            render_system::fog::PrecomputeLightTransmittanceShaderFlags::EnableDebugDisableAabbRayTest;
    if (m_enableTransmittancePrecomputeSetTexelsOfInterest)
        precomputeLightTransmittanceFlags |=
            render_system::fog::PrecomputeLightTransmittanceShaderFlags::EnableDebugSetTexelsOfInterest;

    render_system::fog::DispatchInfo dInfo{.indirectBuffer = activeRayBuffer,
                                           .shaderOptionFlags =
                                               render_system::fog::Pack(render_system::fog::InitShaderFlags::None,
                                                                        precomputeLightTransmittanceFlags, marchFlags)};

    m_chunkHandler.recordCommands(dInfo, ft, tInfo, m_pipeInfo);
}

void VolumeRenderPhase::setShaderFlag(render_system::fog::MarchShaderFlags flag, bool state) noexcept
{
    switch (flag)
    {
    case (render_system::fog::MarchShaderFlags::EnableDebugHighlightShadows):
        m_enableShadowMapDebug = state;
        break;
    case (render_system::fog::MarchShaderFlags::EnableDebugHighlightCutoffValue):
        m_enableColorDebugCutoff = state;
        break;
    case (render_system::fog::MarchShaderFlags::EnableDebugTransmittanceMap):
        m_enableTransmittanceMapDebug = state;
        break;
    case (render_system::fog::MarchShaderFlags::EnableDebugForceMarchCalculateTransmittance):
        m_enableForceMarchCalculateTransmittance = state;
        break;
    default:
        star::core::logging::warning("Attempted to set an unsupported dynamic march shader flag -- ignoring");
        break;
    }
}

void VolumeRenderPhase::setShaderFlag(render_system::fog::PrecomputeLightTransmittanceShaderFlags flag,
                                      bool state) noexcept
{
    switch (flag)
    {
    case (render_system::fog::PrecomputeLightTransmittanceShaderFlags::EnableDebugSetAreasInShadow):
        m_enableTransmittancePrecomputeSetAreasInShadow = state;
        break;
    case (render_system::fog::PrecomputeLightTransmittanceShaderFlags::EnableDebugDisableAabbRayTest):
        m_enableTransmittancePrecomputeDisableAabbRayTest = state;
        break;
    case (render_system::fog::PrecomputeLightTransmittanceShaderFlags::EnableDebugSetTexelsOfInterest):
        m_enableTransmittancePrecomputeSetTexelsOfInterest = state;
        break;
    default:
        star::core::logging::warning(
            "Attempted to set an unsupported dynamic precompute light transmittance shader flag -- ignoring");
        break;
    }
}

bool VolumeRenderPhase::isShaderFlagEnabled(render_system::fog::MarchShaderFlags flag) const noexcept
{
    switch (flag)
    {
    case (render_system::fog::MarchShaderFlags::EnableDebugHighlightShadows):
        return m_enableShadowMapDebug;
    case (render_system::fog::MarchShaderFlags::EnableDebugHighlightCutoffValue):
        return m_enableColorDebugCutoff;
    case (render_system::fog::MarchShaderFlags::EnableDebugTransmittanceMap):
        return m_enableTransmittanceMapDebug;
    case (render_system::fog::MarchShaderFlags::EnableDebugForceMarchCalculateTransmittance):
        return m_enableForceMarchCalculateTransmittance;
    default:
        return false;
    }
}

bool VolumeRenderPhase::isShaderFlagEnabled(
    render_system::fog::PrecomputeLightTransmittanceShaderFlags flag) const noexcept
{
    switch (flag)
    {
    case (render_system::fog::PrecomputeLightTransmittanceShaderFlags::EnableDebugSetAreasInShadow):
        return m_enableTransmittancePrecomputeSetAreasInShadow;
    case (render_system::fog::PrecomputeLightTransmittanceShaderFlags::EnableDebugDisableAabbRayTest):
        return m_enableTransmittancePrecomputeDisableAabbRayTest;
    case (render_system::fog::PrecomputeLightTransmittanceShaderFlags::EnableDebugSetTexelsOfInterest):
        return m_enableTransmittancePrecomputeSetTexelsOfInterest;
    default:
        return false;
    }
}

bool VolumeRenderPhase::toggleShaderFlag(render_system::fog::MarchShaderFlags flag) noexcept
{
    switch (flag)
    {
    case (render_system::fog::MarchShaderFlags::EnableDebugHighlightShadows):
        m_enableShadowMapDebug = !m_enableShadowMapDebug;
        return m_enableShadowMapDebug;
    case (render_system::fog::MarchShaderFlags::EnableDebugHighlightCutoffValue):
        m_enableColorDebugCutoff = !m_enableColorDebugCutoff;
        return m_enableColorDebugCutoff;
    case (render_system::fog::MarchShaderFlags::EnableDebugTransmittanceMap):
        m_enableTransmittanceMapDebug = !m_enableTransmittanceMapDebug;
        return m_enableTransmittanceMapDebug;
    case (render_system::fog::MarchShaderFlags::EnableDebugForceMarchCalculateTransmittance):
        m_enableForceMarchCalculateTransmittance = !m_enableForceMarchCalculateTransmittance;
        return m_enableForceMarchCalculateTransmittance;
    default:
        star::core::logging::warning("Attempted to toggle an unsupported dynamic march shader flag -- ignoring");
        return false;
    }
}

bool VolumeRenderPhase::toggleShaderFlag(render_system::fog::PrecomputeLightTransmittanceShaderFlags flag) noexcept
{
    switch (flag)
    {
    case (render_system::fog::PrecomputeLightTransmittanceShaderFlags::EnableDebugSetAreasInShadow):
        m_enableTransmittancePrecomputeSetAreasInShadow = !m_enableTransmittancePrecomputeSetAreasInShadow;
        return m_enableTransmittancePrecomputeSetAreasInShadow;
    case (render_system::fog::PrecomputeLightTransmittanceShaderFlags::EnableDebugDisableAabbRayTest):
        m_enableTransmittancePrecomputeDisableAabbRayTest = !m_enableTransmittancePrecomputeDisableAabbRayTest;
        return m_enableTransmittancePrecomputeDisableAabbRayTest;
    case (render_system::fog::PrecomputeLightTransmittanceShaderFlags::EnableDebugSetTexelsOfInterest):
        m_enableTransmittancePrecomputeSetTexelsOfInterest = !m_enableTransmittancePrecomputeSetTexelsOfInterest;
        return m_enableTransmittancePrecomputeSetTexelsOfInterest;
    default:
        star::core::logging::warning(
            "Attempted to toggle an unsupported dynamic precompute light transmittance shader flag -- ignoring");
        return false;
    }
}

uint64_t VolumeRenderPhase::getTimelineSignalValue(const star::common::FrameTracker &ft) const
{
    return m_chunkHandler.getTimelineDoneSignalValue(ft);
}

std::optional<star::core::device::manager::ManagerCommandBuffer::BufferSubmissionOverride> VolumeRenderPhase::
    getSubmissionOverride()
{
    star::core::device::manager::ManagerCommandBuffer::BufferSubmissionOverride overrideFn =
        [this](star::StarCommandBuffer &buffer, const star::common::FrameTracker &ft,
               vk::Semaphore previousCommandBufferSemaphore, std::span<const star::StarCommandBuffer::Data> dataWaits,
               star::StarQueue &queue) {
            return submitBuffer(buffer, ft, previousCommandBufferSemaphore, dataWaits, queue);
        };
    return overrideFn;
}

vk::Semaphore VolumeRenderPhase::submitBuffer(star::StarCommandBuffer &buffer,
                                              const star::common::FrameTracker &frameTracker,
                                              vk::Semaphore previousCommandBufferSemaphore,
                                              std::span<const star::StarCommandBuffer::Data> dataWaits,
                                              star::StarQueue &queue)
{
    m_chunkHandler.submit(frameTracker, dataWaits, queue, m_commandBuffer);

    return vk::Semaphore();
}

star::StarShaderInfo *VolumeRenderPhase::vdbShaderInfo() const
{
    if (m_materialManager == nullptr || !m_vdbMaterial.isInitialized())
        return nullptr;

    auto *material = m_materialManager->getMaterial(m_vdbMaterial);
    return material != nullptr ? material->getShaderInfo() : nullptr;
}

vk::Buffer VolumeRenderPhase::activeRayStorageBuffer(const size_t index) const
{
    assert(m_bufferManager != nullptr && "Buffer manager must be provided by the phase provider");
    assert(index < m_activeRayStorage.size() && "Requested frame in flight is out of range for ray storage");

    const auto *record = m_bufferManager->get(m_activeRayStorage[index]);
    const auto *buffer = record != nullptr ? record->getBuffer() : nullptr;
    if (buffer == nullptr || buffer->getVulkanBuffer() == VK_NULL_HANDLE)
    {
        star::core::logging::warning(
            "Ray storage buffer is unavailable; the fog dispatch indirect buffer will be null");
        return VK_NULL_HANDLE;
    }

    return buffer->getVulkanBuffer();
}

const star::StarTextures::Texture &VolumeRenderPhase::computeWriteToTexture(const size_t frameInFlight) const
{
    assert(m_imageManager != nullptr && "Image manager must be provided by the phase provider");
    assert(frameInFlight < computeWriteToImages.size() && "Requested frame in flight is out of range for images");

    const auto *record = m_imageManager->get(computeWriteToImages[frameInFlight]);
    assert(record != nullptr && record->getTexture() != nullptr && "Compute write image has not been resolved");

    return *record->getTexture();
}

void VolumeRenderPhase::cacheDependentImagePointers(star::core::device::manager::Image *imgManager)
{
    assert(m_offscreenPhase != nullptr && "Offscreen phase must be set before caching dependent images");

    const auto &colorHandles = m_offscreenPhase->getRenderTargets().colorHandles();
    const auto &depthHandles = m_offscreenPhase->getRenderTargets().depthHandles();
    assert(colorHandles.size() == depthHandles.size() && "Offscreen color/depth handle counts must match");

    const auto cache = [this, imgManager](const star::Handle &handle) {
        auto *record = imgManager->get(handle);
        if (record == nullptr || record->getTexture() == nullptr)
        {
            STAR_THROW("VolumeRenderPhase: dependent image is unavailable. This should never happen. If it does, the "
                       "dependent image was either never created, or deleted early.");
        }

        this->m_renderingContext.recordDependentImage.manualInsert(handle, record->getTexture());
    };

    for (size_t i = 0; i < colorHandles.size(); ++i)
    {
        cache(colorHandles[i]);
        cache(depthHandles[i]);

        if (m_terrainShadowPhase != nullptr)
        {
            const auto &shadowDepthHandles = m_terrainShadowPhase->getRenderTargets().depthHandles();
            if (i < shadowDepthHandles.size())
                cache(shadowDepthHandles[i]);
        }
    }
}

void VolumeRenderPhase::cleanupRender(star::common::IDeviceContext &context)
{
    auto &c = static_cast<star::core::device::DeviceContext &>(context);

    m_renderingContext.cleanupListener(c.getEventBus());

    m_chunkHandler.cleanupRender(c);
    m_distanceComputer.cleanupRender(c);
    if (m_vdbMaterial.isInitialized())
    {
        if (auto *material = c.getGraphicsManagers().materialManager.getMaterial(m_vdbMaterial))
            material->cleanupRender(c);
    }
    m_dynamicShaderInfo->cleanupRender(c.getDevice());
    m_shadowShaderInfo->cleanupRender(c.getDevice());
    m_sceneDepthShaderInfo->cleanupRender(c.getDevice());
    m_shadowDepthShaderInfo->cleanupRender(c.getDevice());

    // The buffer and image managers own these handles and release them at device teardown. Do not delete them here:
    // m_volumeFrameData and ScreenMaterial still hold copies of the same handles, so deleting would leave those
    // resolutions pointing at an unfilled (or reused) manager slot.
    for (auto &buffer : computeRayDistanceBuffers)
    {
        buffer.cleanupRender(c.getDevice().getVulkanDevice());
    }
    for (auto &buffer : computeRayAtCutoffDistanceBuffers)
    {
        buffer.cleanupRender(c.getDevice().getVulkanDevice());
    }

    c.getDevice().getVulkanDevice().destroyPipelineLayout(*this->computePipelineLayout);
}

std::vector<std::pair<vk::DescriptorType, const uint32_t>> VolumeRenderPhase::getDescriptorRequests(
    const int &numFramesInFlight)
{
    return std::vector<std::pair<vk::DescriptorType, const uint32_t>>{
        std::make_pair(vk::DescriptorType::eStorageImage, 1 + (4 * numFramesInFlight * 50)),
        std::make_pair(vk::DescriptorType::eUniformBuffer, 1 + (4 * numFramesInFlight * 50)),
        std::make_pair(vk::DescriptorType::eStorageBuffer, 6 * numFramesInFlight),
        std::make_pair(vk::DescriptorType::eCombinedImageSampler, 807 * numFramesInFlight)};
}

void VolumeRenderPhase::recordDependentDataPipelineBarriers(vk::CommandBuffer &commandBuffer,
                                                            const uint8_t &frameinFlightIndex,
                                                            const uint64_t &frameIndex)
{
}

void VolumeRenderPhase::gatherDependentExternalDataOrderingInfo(star::core::device::DeviceContext &context,
                                                                const uint8_t &frameInFlightIndex)
{
}

void VolumeRenderPhase::updateDependentData(star::core::device::DeviceContext &context,
                                            const uint8_t &frameInFlightIndex)
{
    {
        std::optional<star::core::graphics::SemaphoreSyncPoint> transferWaitOnLastCompute{std::nullopt};
        {
            auto cmd = star::command_order::GetPassInfo{m_commandBuffer};
            context.getCmdBus().submit(cmd);
            const auto &reply = cmd.getReply().get();
            if (reply.signaledSemaphore)
            {
                transferWaitOnLastCompute = star::core::graphics::SemaphoreSyncPoint{
                    .signalValue = reply.currentSignalValue, .semaphore = reply.signaledSemaphore};
            }
        }

        auto fogResult = m_volumeFrameData->frameUpdate(context, transferWaitOnLastCompute);
        star::core::RegisterPendingTransferWaits(context, m_commandBuffer, fogResult.waits, m_renderingContext,
                                                 "VolumeRenderPhase");
    }

    if (m_frameData->getController(m_cameraRole)
            ->willBeUpdatedThisFrame(context.frameTracker().getCurrent().getGlobalFrameCounter(),
                                     context.frameTracker()))
    {
        m_renderingContext.addBufferToRenderingContext(
            context, m_frameData->getController(m_cameraRole)->getHandle(frameInFlightIndex));
    }
}

void VolumeRenderPhase::updateRenderingContext(star::core::device::DeviceContext &context, const uint8_t &)
{
    m_pipeInfo.fogType = currentFogType;

    // Resolve only what this frame records. The handle is what stays stable (the manager's record storage
    // can reallocate), and reading through the live StarPipeline means a rebuilt pipeline is picked up.
    auto &pipelines = context.getPipelineManager();
    const auto resolve = [&pipelines](const star::Handle &handle) {
        if (!handle.isInitialized())
        {
            STAR_THROW("Invalid handle: not initialized.");
        }

        return pipelines.get(handle)->builtPipeline.getVulkanPipeline();
    };

    // The color pass always runs, and it records init and the indirect dispatch ahead of the march.
    m_pipeInfo.initPipeline = resolve(m_pipelines.init);
    m_pipeInfo.indirectDispatchPipeline = resolve(m_pipelines.indirectDispatch);
    m_pipeInfo.colorPipeline = resolve(m_pipelines.fog.activeHandle(m_pipeInfo.fogType));

    m_pipeInfo.transmittancePipeline = Fog::NeedsTransmittancePrecompute(m_pipeInfo.fogType)
                                           ? resolve(m_pipelines.transmittance.activeHandle())
                                           : vk::Pipeline{};
    m_pipeInfo.distancePipeline =
        m_pipeInfo.fogType == Fog::Type::sMarched ? m_distanceComputer.getPipeline() : vk::Pipeline{};
}

std::vector<star::StarBuffers::Buffer> VolumeRenderPhase::createComputeWriteToBuffers(
    star::core::device::DeviceContext &context, const vk::Extent2D &screenSize, const size_t &dataTypeSize,
    const std::string &debugName, const size_t &numToCreate)
{
    auto buffers = std::vector<star::StarBuffers::Buffer>(numToCreate);

    const vk::DeviceSize bufferSize = screenSize.width * screenSize.height * dataTypeSize;
    auto builder =
        star::maker::buffer::MakeBuffer(context.getDevice())
            .setCreateInfo(star::Allocator::AllocationBuilder()
                               .setFlags(VmaAllocationCreateFlagBits::VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT)
                               .setUsage(VMA_MEMORY_USAGE_AUTO)
                               .build(),
                           vk::BufferCreateInfo()
                               .setSharingMode(vk::SharingMode::eExclusive)
                               .setSize(bufferSize)
                               .setUsage(vk::BufferUsageFlagBits::eTransferSrc |
                                         vk::BufferUsageFlagBits::eStorageBuffer |
                                         vk::BufferUsageFlagBits::eTransferDst),
                           debugName)
            .setInstanceCount(1)
            .setInstanceSize(bufferSize);

    const auto makeResult = builder.make(buffers.data(), numToCreate);
    if (!makeResult)
    {
        STAR_THROW("Failed to create compute write to buffers: " + makeResult.error().detail);
    }

    return buffers;
}

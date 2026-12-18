#pragma once

#include "FogControlInfo.hpp"
#include "FogType.hpp"
#include "StarBuffers/Buffer.hpp"
#include "StarShaderInfo.hpp"
#include "StarTextures/Texture.hpp"
#include "VisibilityDistanceCompute.hpp"
#include "core/renderer/FrameData.hpp"
#include "core/renderer/RenderingContext.hpp"
#include "render_system/fog/FogDispatcher.hpp"
#include "render_system/fog/FogRenderResourceFactory.hpp"
#include "render_system/fog/commands/Color.hpp"
#include "render_system/fog/struct/PassInfo.hpp"
#include "render_system/fog/struct/ShaderFlags.hpp"
#include <star_volume/struct/FogInfo.hpp>

#include <starlight/core/renderer/RenderPhase.hpp>
#include <starlight/wrappers/graphics/StarCommandBuffer.hpp>

#include <star_common/FrameTracker.hpp>
#include <star_common/Handle.hpp>
#include <star_common/IDeviceContext.hpp>

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <vulkan/vulkan.hpp>

namespace star
{
class StarCamera;
}

namespace star::ManagerController::RenderResource
{
class Buffer;
} // namespace star::ManagerController::RenderResource

namespace star::core::device::manager
{
class Buffer;
class Image;
class Material;
} // namespace star::core::device::manager

/// @brief Runtime half of the volume (compute) renderer.
class VolumeRenderPhase : public star::core::renderer::RenderPhase
{
  public:
    /// @brief Builds a fully initialized volume compute phase. All dependencies are supplied before build();
    /// build() performs the resource creation, descriptor/pipeline setup, and pass registration.
    class Builder
    {
      public:
        Builder(star::core::device::DeviceContext &context, render_system::fog::FogRenderResourceFactory fogResources)
            : m_context(context), m_fogResources(std::move(fogResources))
        {
        }

        Builder &setInstanceManagers(star::ManagerController::RenderResource::Buffer *instanceManagerInfo,
                                     star::ManagerController::RenderResource::Buffer *instanceManagerNormal);
        Builder &setFrameData(std::shared_ptr<star::core::renderer::FrameData> frameData);
        Builder &setOffscreenPhase(star::core::renderer::RenderPhase *offscreenPhase);
        Builder &setTerrainShadowPhase(star::core::renderer::RenderPhase *terrainShadowPhase);
        Builder &setVolume(std::string sourceFilePath, std::string volumeDisplayName);
        Builder &setCamera(std::shared_ptr<star::StarCamera> camera);
        Builder &setAabbBounds(const std::array<glm::vec4, 2> &aabbBounds);
        Builder &setFogType(Fog::Type type);
        Builder &setFogInfo(star::volume::FogInfo fogInfo);
        Builder &setTransferNeighborHandle(star::Handle handle);

        std::unique_ptr<VolumeRenderPhase> build();

      private:
        star::core::device::DeviceContext &m_context;
        render_system::fog::FogRenderResourceFactory m_fogResources;
        star::ManagerController::RenderResource::Buffer *m_instanceManagerInfo{nullptr};
        star::ManagerController::RenderResource::Buffer *m_instanceManagerNormal{nullptr};
        std::shared_ptr<star::core::renderer::FrameData> m_frameData;
        star::core::renderer::RenderPhase *m_offscreenPhase{nullptr};
        star::core::renderer::RenderPhase *m_terrainShadowPhase{nullptr};
        std::string m_sourceFilePath;
        std::string m_volumeDisplayName;
        std::shared_ptr<star::StarCamera> m_camera;
        std::array<glm::vec4, 2> m_aabbBounds{};
        Fog::Type m_fogType = Fog::Type::sMarched;
        star::volume::FogInfo m_fogInfo{};
        std::optional<star::Handle> m_transferNeighborHandle{std::nullopt};
    };

    virtual ~VolumeRenderPhase() = default;
    VolumeRenderPhase(const VolumeRenderPhase &) = delete;
    VolumeRenderPhase &operator=(const VolumeRenderPhase &) = delete;
    VolumeRenderPhase(VolumeRenderPhase &&) = delete;
    VolumeRenderPhase &operator=(VolumeRenderPhase &&) = delete;

    virtual void frameUpdate(star::common::IDeviceContext &context) override;
    virtual void cleanupRender(star::common::IDeviceContext &context) override;
    virtual void recordCommandBuffer(star::StarCommandBuffer &commandBuffer,
                                     const star::common::FrameTracker &frameTracker,
                                     const uint64_t &frameIndex) override;

    bool isRenderReady(star::core::device::DeviceContext &context);

    uint64_t getTimelineSignalValue(const star::common::FrameTracker &frameTracker) const;

    /// @brief Handles of the compute-written images owned by the device's Image manager, one per frame in flight.
    const std::vector<star::Handle> &getRenderToImages() const
    {
        return this->computeWriteToImages;
    }

    /// @brief The compute-written image for `frameInFlight`, resolved through the device's Image manager.
    const star::StarTextures::Texture &computeWriteToTexture(size_t frameInFlight) const;
    vk::Image computeWriteToImage(size_t frameInFlight) const
    {
        return computeWriteToTexture(frameInFlight).getVulkanImage();
    }
    void setFogType(Fog::Type type)
    {
        this->currentFogType = std::move(type);
    }
    Fog::Type getFogType() const
    {
        return this->currentFogType;
    }

    void setActiveVariant(Fog::Type type, std::uint32_t variantIndex)
    {
        m_pipelines.fog.setActiveVariant(type, variantIndex);
    }
    std::uint32_t getActiveVariant(Fog::Type type) const
    {
        return m_pipelines.fog.getActiveVariant(type);
    }

    /// @brief Selects the transmittance precompute variant bound from the next frame's resolve. Unknown names are
    /// ignored (asserted in debug builds); no resource is rebuilt, only the bound pipeline changes.
    void setTransmittanceVariant(std::string_view name)
    {
        m_pipelines.transmittance.setActiveVariant(name);
    }
    /// @brief Index-based form of setTransmittanceVariant; matches the order of transmittanceVariantNames().
    void setTransmittanceVariant(std::uint32_t variantIndex)
    {
        m_pipelines.transmittance.setActiveVariant(variantIndex);
    }
    /// @brief The transmittance variants this phase built, in plan order; the first entry is the default.
    std::span<const std::string_view> transmittanceVariantNames() const
    {
        return m_pipelines.transmittance.variantNames();
    }
    /// @brief Index of the transmittance variant registered under `name` (same order as transmittanceVariantNames()),
    /// or nullopt when the name is unknown to this set.
    std::optional<std::uint32_t> getTransmittanceVariantIndex(std::string_view name) const
    {
        const std::optional<std::size_t> index = m_pipelines.transmittance.getVariantIndex(name);
        return index ? std::optional<std::uint32_t>(static_cast<std::uint32_t>(*index)) : std::nullopt;
    }
    /// @brief Name of the transmittance variant currently selected, for GUI round-tripping.
    std::string_view activeTransmittanceVariant() const
    {
        return m_pipelines.transmittance.activeVariant();
    }
    /// @brief Index of the currently selected transmittance variant, or nullopt before a set is prepared.
    std::optional<std::uint32_t> activeTransmittanceVariantIndex() const
    {
        const std::optional<std::size_t> index = m_pipelines.transmittance.activeVariantIndex();
        return index ? std::optional<std::uint32_t>(static_cast<std::uint32_t>(*index)) : std::nullopt;
    }

    const star::StarBuffers::Buffer &getRayDistanceBufferAt(const size_t &index) const
    {
        assert(index < computeRayDistanceBuffers.size() && "Requested index out of range for getRayDistanceBuffers");

        return computeRayDistanceBuffers[index];
    }

    const star::StarBuffers::Buffer &getRayAtCutoffBufferAt(const size_t &index) const
    {
        assert(index < computeRayAtCutoffDistanceBuffers.size());

        return computeRayAtCutoffDistanceBuffers[index];
    }

    star::volume::FogInfo &getFogInfo()
    {
        return m_fogController->getFogInfo();
    }
    const star::volume::FogInfo &getFogInfo() const
    {
        return m_fogController->getFogInfo();
    }
    [[nodiscard]] const std::vector<star::Handle> &getTimelineSemaphores() const
    {
        return m_timelineSemaphores;
    }
    [[nodiscard]] const star::Handle &getVDBMaterial() const noexcept
    {
        return m_vdbMaterial;
    }

    void setShaderFlag(render_system::fog::MarchShaderFlags flag, bool state) noexcept;
    void setShaderFlag(render_system::fog::PrecomputeLightTransmittanceShaderFlags flag, bool state) noexcept;
    bool isShaderFlagEnabled(render_system::fog::MarchShaderFlags flag) const noexcept;
    bool isShaderFlagEnabled(render_system::fog::PrecomputeLightTransmittanceShaderFlags flag) const noexcept;
    bool toggleShaderFlag(render_system::fog::MarchShaderFlags flag) noexcept;
    bool toggleShaderFlag(render_system::fog::PrecomputeLightTransmittanceShaderFlags flag) noexcept;

  protected:
    virtual std::optional<star::core::device::manager::ManagerCommandBuffer::BufferSubmissionOverride>
    getSubmissionOverride() override;

  private:
    VolumeRenderPhase() = default;

    render_system::fog::PassPipelineInfo m_pipeInfo;
    render_system::fog::VolumePipelineSet m_pipelines;
    std::shared_ptr<star::core::renderer::FrameData> m_frameData;
    std::shared_ptr<star::core::renderer::FrameData> m_volumeFrameData;
    star::Handle m_cameraRole{};
    star::core::renderer::RenderPhase *m_offscreenPhase = nullptr;
    star::core::renderer::RenderPhase *m_terrainShadowPhase = nullptr;
    star::core::renderer::RenderingContext m_renderingContext = star::core::renderer::RenderingContext();
    star::Handle cameraShaderInfo, vdbInfoFog, screenSizedRandomTexture;
    std::shared_ptr<FogInfoController> m_fogController;
    std::unique_ptr<star::StarShaderInfo> m_dynamicShaderInfo{nullptr}, m_shadowShaderInfo{nullptr},
        m_sceneDepthShaderInfo{nullptr};
    std::unique_ptr<star::StarShaderInfo> m_shadowDepthShaderInfo{nullptr};

    // TODO: Remove
    std::vector<star::Handle> aabbInfoBuffers;

    std::vector<star::Handle> computeWriteToImages;
    std::vector<star::StarBuffers::Buffer> computeRayDistanceBuffers, computeRayAtCutoffDistanceBuffers;
    std::vector<star::Handle> m_timelineSemaphores;
    VisibilityDistanceCompute m_distanceComputer;
    render_system::fog::FogDispatcher m_chunkHandler;
    /// @brief Frame-in-flight ray storage buffers owned by the engine's buffer manager. Handles stay stable even if
    /// manager storage reallocates; resolve through m_bufferManager when a Vulkan handle is needed.
    std::vector<star::Handle> m_activeRayStorage;
    star::Handle m_vdbMaterial;
    star::core::device::manager::Buffer *m_bufferManager{nullptr};
    star::core::device::manager::Image *m_imageManager{nullptr};
    star::core::device::manager::Material *m_materialManager{nullptr};
    uint32_t transferQueueFamilyIndex{0};
    std::optional<star::Handle> m_transferNeighborHandle{std::nullopt};
    std::unique_ptr<vk::PipelineLayout> computePipelineLayout = std::unique_ptr<vk::PipelineLayout>();
    Fog::Type currentFogType = Fog::Type::sMarched;
    bool m_enableColorDebugCutoff{false};
    bool m_enableShadowMapDebug{false};
    bool m_enableTransmittanceMapDebug{false};
    bool m_enableForceMarchCalculateTransmittance{false};
    bool m_enableTransmittancePrecomputeSetAreasInShadow{false};
    bool m_enableTransmittancePrecomputeDisableAabbRayTest{false};
    bool m_enableTransmittancePrecomputeSetTexelsOfInterest{false};
    bool isReady{false};
    star::core::CommandBus *m_cmdBus{nullptr};
    vk::Device m_device{VK_NULL_HANDLE};

    vk::Semaphore submitBuffer(star::StarCommandBuffer &buffer, const star::common::FrameTracker &frameTracker,
                               vk::Semaphore previousCommandBufferSemaphore,
                               std::span<const star::StarCommandBuffer::Data> dataWaits, star::StarQueue &queue);

    void recordCommands(vk::CommandBuffer &commandBuffer, const star::common::FrameTracker &frameTracker,
                        const uint64_t &frameIndex);

    /// @brief Resolve this frame's ray storage buffer through the manager.
    vk::Buffer activeRayStorageBuffer(size_t index) const;

    /// @brief Descriptor sets owned by the VDB material (pipeline sets 0-1), or nullptr if not built yet.
    [[nodiscard]] star::StarShaderInfo *vdbShaderInfo() const;

    static std::vector<std::pair<vk::DescriptorType, const uint32_t>> getDescriptorRequests(int numFramesInFlight);

    static std::vector<star::StarBuffers::Buffer> createComputeWriteToBuffers(
        star::core::device::DeviceContext &context, const vk::Extent2D &screenSize, const size_t &dataTypeSize,
        const std::string &debugName, const size_t &numToCreate);

    void recordDependentDataPipelineBarriers(vk::CommandBuffer &commandBuffer, uint8_t frameinFlightIndex,
                                             const uint64_t &frameIndex);

    void gatherDependentExternalDataOrderingInfo(star::core::device::DeviceContext &context,
                                                 uint8_t frameInFlightIndex);

    void updateDependentData(star::core::device::DeviceContext &context, uint8_t frameInFlightIndex);

    /// @brief Re-resolve the offscreen and terrain-shadow color/depth textures from the Image manager.
    void cacheDependentImagePointers(star::core::device::manager::Image *imgManager);

    void updateRenderingContext(star::core::device::DeviceContext &context, uint8_t frameInFlightIndex);
};

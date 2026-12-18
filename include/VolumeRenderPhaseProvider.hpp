#pragma once

#include "FogType.hpp"
#include "StarCamera.hpp"
#include "core/renderer/FrameData.hpp"
#include "render_system/fog/FogRenderResourceFactory.hpp"
#include <star_volume/struct/FogInfo.hpp>

#include <starlight/core/renderer/IRenderPhaseProvider.hpp>

#include <star_common/Handle.hpp>

#include <array>
#include <memory>
#include <optional>
#include <string>

namespace star::ManagerController::RenderResource
{
class Buffer;
}
class VolumeRenderPhaseProvider : public star::core::renderer::IRenderPhaseProvider
{
  public:
    VolumeRenderPhaseProvider(render_system::fog::FogRenderResourceFactory fogResources,
                              star::ManagerController::RenderResource::Buffer *instanceManagerInfo,
                              star::ManagerController::RenderResource::Buffer *instanceNormalInfo,
                              std::shared_ptr<star::core::renderer::FrameData> frameData,
                              star::Handle offscreenPhaseHandle, std::string sourceFilePath,
                              std::string volumeDisplayName, std::shared_ptr<star::StarCamera> camera,
                              const std::array<glm::vec4, 2> &aabbBounds);
    virtual ~VolumeRenderPhaseProvider() = default;
    VolumeRenderPhaseProvider(const VolumeRenderPhaseProvider &) = delete;
    VolumeRenderPhaseProvider &operator=(const VolumeRenderPhaseProvider &) = delete;
    VolumeRenderPhaseProvider(VolumeRenderPhaseProvider &&) = default;
    VolumeRenderPhaseProvider &operator=(VolumeRenderPhaseProvider &&) = default;

    /// Initial fog configuration, set by the application before the provider is
    /// handed to the scene (the phase is not built yet). build() applies these
    /// to the phase's fog controller.
    star::volume::FogInfo &getFogInfo()
    {
        return m_fogInfo;
    }
    void setFogType(Fog::Type type)
    {
        m_fogType = std::move(type);
    }
    void setTransferNeighborHandle(star::Handle handle)
    {
        m_transferNeighborHandle = std::move(handle);
    }
    void setOffscreenPhaseHandle(star::Handle handle)
    {
        m_offscreenPhaseHandle = std::move(handle);
    }
    void setShadowTerrainPhaseHandle(star::Handle handle)
    {
        m_shadowTerrainPhaseHandle = std::move(handle);
    }

    virtual std::unique_ptr<star::core::renderer::RenderPhase> build(
        star::core::device::DeviceContext &context, star::core::renderer::RenderPhaseRegistry &phases) override;

  private:
    render_system::fog::FogRenderResourceFactory m_fogResources;
    star::ManagerController::RenderResource::Buffer *m_infoManagerInstanceModel{nullptr};
    star::ManagerController::RenderResource::Buffer *m_infoManagerInstanceNormal{nullptr};
    std::shared_ptr<star::core::renderer::FrameData> m_frameData;
    star::Handle m_offscreenPhaseHandle{};
    star::Handle m_shadowTerrainPhaseHandle{};
    std::string m_sourceFilePath;
    std::string m_volumeDisplayName;
    std::shared_ptr<star::StarCamera> m_camera;
    std::array<glm::vec4, 2> m_aabbBounds;

    star::volume::FogInfo m_fogInfo;
    Fog::Type m_fogType = Fog::Type::sMarched;
    std::optional<star::Handle> m_transferNeighborHandle{std::nullopt};
};
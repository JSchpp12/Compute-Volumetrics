#include "VolumeRenderPhaseProvider.hpp"

#include "renderer/VolumeRenderPhase.hpp"

#include <starlight/core/renderer/RenderPhaseRegistry.hpp>

#include <cassert>
#include <memory>
#include <utility>

VolumeRenderPhaseProvider::VolumeRenderPhaseProvider(
    render_system::fog::FogRenderResourceFactory fogResources,
    star::ManagerController::RenderResource::Buffer *instanceManagerInfo,
    star::ManagerController::RenderResource::Buffer *instanceNormalInfo,
    std::shared_ptr<star::core::renderer::FrameData> frameData, star::Handle offscreenPhaseHandle,
    std::string sourceFilePath, std::string volumeDisplayName, std::shared_ptr<star::StarCamera> camera,
    const std::array<glm::vec4, 2> &aabbBounds)
    : m_fogResources(std::move(fogResources)), m_infoManagerInstanceModel(instanceManagerInfo),
      m_infoManagerInstanceNormal(instanceNormalInfo), m_frameData(std::move(frameData)),
      m_offscreenPhaseHandle(std::move(offscreenPhaseHandle)), m_sourceFilePath(std::move(sourceFilePath)),
      m_volumeDisplayName(std::move(volumeDisplayName)), m_camera(std::move(camera)), m_aabbBounds(aabbBounds)
{
}

std::unique_ptr<star::core::renderer::RenderPhase> VolumeRenderPhaseProvider::build(
    star::core::device::DeviceContext &c, star::core::renderer::RenderPhaseRegistry &phases)
{
    assert(m_shadowTerrainPhaseHandle.isInitialized() && "Shadow registration was never provided");

    auto *offscreenPhase = phases.getPhase(m_offscreenPhaseHandle);
    assert(offscreenPhase != nullptr && "offscreen render phase must be built before the volume render phase");

    auto *shadowPhase = phases.getPhase(m_shadowTerrainPhaseHandle);
    assert(shadowPhase != nullptr && "Terrain shadow phase must be defined before volume");

    auto phase = VolumeRenderPhase::Builder(c, m_fogResources)
                     .setInstanceManagers(m_infoManagerInstanceModel, m_infoManagerInstanceNormal)
                     .setFrameData(m_frameData)
                     .setOffscreenPhase(offscreenPhase)
                     .setTerrainShadowPhase(shadowPhase)
                     .setVolume(m_sourceFilePath, m_volumeDisplayName)
                     .setCamera(m_camera)
                     .setAabbBounds(m_aabbBounds)
                     .build();

    // apply the initial fog config the application threaded in before build()
    phase->setFogInfo(std::move(m_fogInfo));
    phase->setFogType(m_fogType);
    if (m_transferNeighborHandle.has_value())
        phase->setTransferNeighborHandle(m_transferNeighborHandle.value());

    return phase;
}

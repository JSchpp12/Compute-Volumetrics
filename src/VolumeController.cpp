#include "VolumeController.hpp"

#include "Volume.hpp"

#include <starlight/core/device/DeviceContext.hpp>
#include <starlight/core/logging/LoggingFactory.hpp>

#include <utility>

void VolumeController::attachVolume(star::core::device::DeviceContext &context, Volume &volume,
                                    const star::Handle &passCommandBuffer)
{
    m_volume = &volume;
    m_passCommandBuffer = passCommandBuffer;

    if (m_evtBus == nullptr)
    {
        m_evtBus = &context.getEventBus();
        m_listenForRollback.init(context.getEventBus());
        m_listenForCommitted.init(context.getEventBus());
    }
}

void VolumeController::detachVolume(star::common::EventBus &eventBus)
{
    if (m_evtBus == nullptr)
        return;

    m_listenForRollback.cleanup(eventBus);
    m_listenForCommitted.cleanup(eventBus);
    m_evtBus = nullptr;
}

void VolumeController::onMaterialSwapRolledBack(const star::event::MaterialSwapRolledBack &event, bool &keepAlive)
{
    keepAlive = true;

    // The committed handle is untouched, so dropping the in-flight record restores the active volume by itself.
    if (m_inFlight.has_value() && m_inFlight->material == event.getMaterial())
        m_inFlight.reset();
}

void VolumeController::onMaterialSwapCommitted(const star::event::MaterialSwapCommitted &event, bool &keepAlive)
{
    keepAlive = true;

    event.getResults().forEach([this](const star::MaterialSwapCommitInfo &commit) {
        if (m_inFlight.has_value() && m_inFlight->material == commit.material)
        {
            m_committed = m_inFlight->requested;
            m_inFlight.reset();
        }
    });
}

void VolumeController::request(star::Handle handle)
{
    m_pending = std::move(handle);
}

void VolumeController::apply(star::core::device::DeviceContext &context)
{
    (void)context;

    if (!m_pending.has_value())
        return;

    if (m_volume == nullptr || !m_passCommandBuffer.isInitialized())
    {
        star::core::logging::warning("Volume swap requested before the volume or its render pass was attached; "
                                     "ignoring");
        m_pending.reset();
        return;
    }

    const auto requested = *m_pending;
    const auto active = activeHandle();
    if (active.has_value() && *active == requested)
    {
        m_pending.reset();
        return;
    }

    // TODO: resolve the requested volume, build its VDB buffer/readiness, and submit SetMaterialResource targeting
    // the VDB material on the volume phase (material = getVDBMaterial(), setIndex = 1, bindingIndex = 1).
    star::core::logging::warning("VolumeController::apply: volume swapping is not implemented yet; ignoring request");
    m_pending.reset();
}

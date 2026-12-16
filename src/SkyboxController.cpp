#include "SkyboxController.hpp"

#include "loader/SceneLoaders.hpp"

#include <star_skybox/command/GetSkyboxRegistration.hpp>
#include <star_skybox/context/SkyboxContext.hpp>
#include <star_skybox/maker/MakeSkybox.hpp>

#include <starlight/command/material/SetMaterialResource.hpp>
#include <starlight/core/Exceptions.hpp>
#include <starlight/core/condition/RegisterTransferWait.hpp>
#include <starlight/core/device/DeviceContext.hpp>
#include <starlight/core/helper/readiness_condition/ReadinessConditionHelpers.hpp>
#include <starlight/core/logging/LoggingFactory.hpp>
#include <starlight/object/StarObject.hpp>

#include <string>
#include <utility>

std::shared_ptr<star::StarObject> SkyboxController::createSkybox(star::core::device::DeviceContext &context,
                                                                 star::skybox::SkyboxContext &skyboxContext)
{
    m_skybox.reset();
    m_committed.reset();
    m_pending.reset();
    m_inFlight.reset();

    star::skybox::command::GetSkyboxRegistration command;
    context.getCmdBus().submit(command);
    // The reply is a non-copyable view into the command; anything kept must be copied out now.
    const auto &registrations = command.getReply();

    if (!registrations)
        STAR_THROW("Skybox library lookup failed: " + std::string{registrations.error().what()});

    if (registrations.empty())
        STAR_THROW("Skybox library is empty; cannot create the initial skybox");

    // The registration list is sorted (display name, then filename), so the first entry is a stable default. Selections
    // made after startup go through request()/apply().
    const auto &initial = registrations.front();

    if (!initial.info.has_value())
        STAR_THROW("Failed to resolve skybox '" + initial.getDisplayName() + "': " + initial.error);

    // The single skybox creator: the object and its initial resource are built together. Later selections swap the
    // same object's material resource through apply().
    m_skybox = loader::LoadSkybox(context, skyboxContext, initial.getTexturePath(), *initial.info);
    m_committed = initial.handle;

    m_cachedActiveInfo = *initial.info;
    return m_skybox;
}

void SkyboxController::attachSkybox(star::core::device::DeviceContext &context, const star::Handle &passCommandBuffer)
{
    m_passCommandBuffer = passCommandBuffer;

    if (m_evtBus == nullptr)
    {
        m_evtBus = &context.getEventBus();
        m_listenForRollback.init(context.getEventBus());
        m_listenForCommitted.init(context.getEventBus());
    }
}

void SkyboxController::detachSkybox(star::common::EventBus &eventBus)
{
    if (m_evtBus == nullptr)
        return;

    m_listenForRollback.cleanup(eventBus);
    m_listenForCommitted.cleanup(eventBus);
    m_evtBus = nullptr;
}

void SkyboxController::onMaterialSwapRolledBack(const star::event::MaterialSwapRolledBack &event, bool &keepAlive)
{
    keepAlive = true;

    // The committed handle is untouched, so dropping the in-flight record restores the active skybox by itself.
    if (m_inFlight.has_value() && m_inFlight->material == event.getMaterial())
        m_inFlight.reset();
}

void SkyboxController::onMaterialSwapCommitted(const star::event::MaterialSwapCommitted &event, bool &keepAlive)
{
    keepAlive = true;

    event.getResults().forEach([this](const star::MaterialSwapCommitInfo &commit) {
        if (m_inFlight.has_value() && m_inFlight->material == commit.material)
        {
            m_cachedActiveInfo = std::move(m_inFlight->requestedInfo);
            m_committed = m_inFlight->requested;
            m_inFlight.reset();
        }
    });
}

void SkyboxController::request(star::Handle handle)
{
    m_pending = std::move(handle);
}

void SkyboxController::apply(star::core::device::DeviceContext &context, star::skybox::SkyboxContext &skyboxContext)
{
    if (!m_pending.has_value())
        return;

    const star::Handle requested = *m_pending;

    if (!m_skybox || !m_passCommandBuffer.isInitialized())
    {
        star::core::logging::warning("Skybox swap requested before the skybox or its render pass was attached; "
                                     "ignoring");
        m_pending.reset();
        return;
    }

    const auto active = activeHandle();
    if (active.has_value() && *active == requested)
    {
        m_pending.reset();
        return;
    }

    // Resolve the requested entry through the file service; this runs once per actual swap.
    star::skybox::command::GetSkyboxRegistration lookup{star::skybox::command::ByHandle{requested}};
    context.getCmdBus().submit(lookup);
    const auto &reply = lookup.getReply();
    if (!reply)
    {
        star::core::logging::warning("Skybox swap requested for an unknown handle; ignoring: ", reply.error().what());
        m_pending.reset();
        return;
    }
    if (reply.empty())
    {
        star::core::logging::warning("Skybox swap requested for an unknown handle; ignoring");
        m_pending.reset();
        return;
    }

    const auto &entry = reply.front();

    const auto &materials = m_skybox->getMaterialHandles();
    if (materials.empty())
    {
        // The scene's prepRender has not created the materials yet; retry on the next frame.
        return;
    }

    // Only one swap per material may be in flight. Submitting a second would discard the older swap's rollback
    // record, so a late rollback could restore the wrong active handle or rebind an already-retired image.
    const bool swapPending = m_inFlight.has_value() && m_inFlight->material == materials.front();
    if (swapPending)
    {
        star::core::logging::warning("Skybox swap to '", entry.getDisplayName(),
                                     "' rejected: a previous swap is still pending");
        m_pending.reset();
        return;
    }

    if (!entry.info.has_value())
    {
        star::core::logging::warning("Skybox info for '", entry.getDisplayName(), "' failed: ", entry.error);
        m_pending.reset();
        return;
    }

    try
    {
        auto made = star::skybox::maker::MakeSkybox(context, skyboxContext)
                        .setTexture(entry.getTexturePath().string())
                        .setInfo(*entry.info)
                        .useGPUSampling()
                        .make();

        star::core::condition::ReadinessCondition readiness;
        star::core::condition::GpuTimelineWait gpuWait;
        if (made.condition.has_value())
            star::core::AddReadinessConditions(readiness, *made.condition);
        if (made.wait.has_value())
        {
            const auto transferReadiness = star::core::condition::MakeTransferReadinessCondition(context, *made.wait);
            star::core::AddReadinessConditions(readiness, transferReadiness);
            gpuWait = star::core::condition::GpuTimelineWait{.semaphoreRecord = made.wait->semaphoreRecord,
                                                             .stages = made.wait->stages};
        }

        star::command::material::SetMaterialResource setResourceCommand{
            star::command::material::MaterialTarget{.material = materials.front()}, m_passCommandBuffer,
            star::command::material::set_material_resource::IncomingResource{
                .handle = made.resource, .readiness = std::move(readiness), .gpuWait = std::move(gpuWait)},
            std::move(made.prep)};
        context.getCmdBus().submit(setResourceCommand);

        const auto result = setResourceCommand.getReply().get();
        if (!result.has_value())
        {
            switch (result.error().reason)
            {
            case star::exception::SwapException::Reason::PreparationFailed:
                star::core::logging::warning("Skybox swap to '", entry.getDisplayName(),
                                             "' was rejected: resource preparation failed (", result.error().detail,
                                             ")");
                break;
            case star::exception::SwapException::Reason::GpuWaitConditionsInvalid:
                star::core::logging::warning("Skybox swap to '", entry.getDisplayName(),
                                             "' was rejected: GPU wait conditions invalid (", result.error().detail,
                                             ")");
                break;
            default:
                star::core::logging::warning("Skybox swap to '", entry.getDisplayName(),
                                             "' was rejected: ", result.error().what(), " (", result.error().detail,
                                             ")");
                break;
            }
        }
        else
        {
            m_inFlight =
                InFlightSwap{.material = materials.front(), .requested = requested, .requestedInfo = *entry.info};

            star::core::logging::info("Skybox swap to '", entry.getDisplayName(),
                                      "' accepted; material commits when ready");
        }
    }
    catch (const std::exception &e)
    {
        star::core::logging::warning("Skybox swap to '", entry.getDisplayName(), "' failed: ", e.what());
    }

    m_pending.reset();
}

#include "InteractiveApplication.hpp"

#ifdef STAR_ENABLE_PRESENTATION

#include "OffscreenRenderPhase.hpp"

#include <star_common/helper/StringHelpers.hpp>
#include <star_skybox/command/GetSkyboxRegistration.hpp>
#include <star_windowing/InteractivityBus.hpp>
#include <star_windowing/SwapChainRenderPhaseProvider.hpp>
#include <star_windowing/command/CreateGui.hpp>
#include <star_windowing/event/RequestSwapChainFromService.hpp>
#include <starlight/command/SaveSceneState.hpp>
#include <starlight/command/command_order/TriggerPass.hpp>
#include <starlight/core/device/managers/Image.hpp>
#include <starlight/core/json/glm_json.hpp>
#include <starlight/core/logging/LoggingFactory.hpp>
#include <starlight/event/TriggerScreenshot.hpp>

#include <iostream>
#include <span>
#include <string>
#include <utility>

static void TriggerSubmissionOfTerrainDraw(star::core::device::manager::ManagerCommandBuffer &mgrCmdBuff,
                                           const star::core::CommandBus &cmdBus, const star::common::FrameTracker &ft,
                                           const OffscreenRenderPhase &offscreenRenderer) noexcept
{
    const size_t ii = static_cast<size_t>(ft.getCurrent().getFrameInFlightIndex());
    const auto &c = offscreenRenderer.getCommandBuffer();

    star::command_order::TriggerPass trigger;
    trigger.setTimelineSemaphore(offscreenRenderer.getTimelineSemaphores()[ii])
        .setSignalValue(ft.getCurrent().getNumTimesFrameProcessed() + 1)
        .setPass(c);

    cmdBus.submit(trigger);
};

static void TriggerSubmissionOfCompute(const star::core::CommandBus &cmdBus,
                                       star::core::device::manager::Semaphore &mgrSemaphore,
                                       star::common::EventBus &evtBus, const Volume &volume,
                                       const star::common::FrameTracker &ft) noexcept
{
    const size_t ii = static_cast<size_t>(ft.getCurrent().getFrameInFlightIndex());

    auto value = volume.getRenderer().getTimelineSignalValue(ft);

    cmdBus.submit(star::command_order::TriggerPass()
                      .setPass(volume.getRenderer().getCommandBuffer())
                      .setTimelineSemaphore(volume.getRenderer().getTimelineSemaphores()[ii])
                      .setSignalValue(std::move(value)));
}

void InteractiveApplication::frameUpdate(star::core::SystemContext &context)
{
    const auto timeNow = std::chrono::steady_clock::now();

    float dTime = std::chrono::duration<float>(timeNow - m_timeLastFrame).count();
    m_timeLastFrame = timeNow;

    auto &d = context.getAllDevices().getData()[0];
    submitPasses(d);

    const float moveAmount = m_interactiveConfig.objectMovementSpeed * dTime;
    if (m_actDir[star::Type::Axis::x])
    {
        switch (m_mode)
        {
        case (ModifyMode::movement): {
            const glm::vec3 dir{moveAmount, 0.0f, 0.0f};
            m_volume->getInstance(0).moveRelative(m_invAct ? -dir : dir);
            break;
        }

        case (ModifyMode::rotation_relative): {
            m_volume->getInstance(0).rotateRelative(star::Type::Axis::x, 90.0f);
            m_actDir[star::Type::Axis::x] = false;
            break;
        }

        case (ModifyMode::rotation_global): {
            m_volume->getInstance(0).rotateGlobal(star::Type::Axis::x, 90.0f);
            m_actDir[star::Type::Axis::x] = false;
            break;
        }
        }
    }
    else if (m_actDir[star::Type::Axis::y])
    {
        switch (m_mode)
        {
        case (ModifyMode::movement): {
            const glm::vec3 dir{0.0f, moveAmount, 0.0f};
            m_volume->getInstance(0).moveRelative(m_invAct ? -dir : dir);
            break;
        }
        case (ModifyMode::rotation_relative): {
            m_volume->getInstance(0).rotateRelative(star::Type::Axis::y, 90.0f);
            m_actDir[star::Type::Axis::y] = false;
            break;
        }
        case (ModifyMode::rotation_global): {
            m_volume->getInstance(0).rotateGlobal(star::Type::Axis::y, 90.0f);
            m_actDir[star::Type::Axis::y] = false;
            break;
        }
        }
    }
    else if (m_actDir[star::Type::Axis::z])
    {
        switch (m_mode)
        {
        case (ModifyMode::movement): {
            const glm::vec3 dir{0.0f, 0.0f, moveAmount};
            m_volume->getInstance(0).moveRelative(m_invAct ? -dir : dir);
            break;
        }

        case (ModifyMode::rotation_relative): {
            m_volume->getInstance(0).rotateRelative(star::Type::Axis::z, 90.0f * dTime);
            m_actDir[star::Type::Axis::z] = false;
            break;
        }
        case (ModifyMode::rotation_global): {
            m_volume->getInstance(0).rotateGlobal(star::Type::Axis::z, 90.0f * dTime);
            m_actDir[star::Type::Axis::z] = false;
            break;
        }
        }
    }

    if (m_flipScreenshotState)
    {
        m_triggerScreenshot = !m_triggerScreenshot;
        std::ostringstream oss;
        if (m_triggerScreenshot)
        {
            oss << "Starting screen capture on frame: ";
        }
        else
        {
            oss << "Ending screen capture on frame: ";
        }
        oss << context.getAllDevices().getData()[0].frameTracker().getCurrent().getGlobalFrameCounter();
        star::core::logging::info(oss.str());
    }

    if (m_switchMode)
    {
        switch (m_mode)
        {
        case (ModifyMode::movement): {
            m_mode = ModifyMode::rotation_global;
            star::core::logging::info("Set mode: rotation_relative");
            break;
        }

        case (ModifyMode::rotation_global): {
            m_mode = ModifyMode::rotation_relative;
            star::core::logging::info("Set mode: rotation_global");
            break;
        }

        case (ModifyMode::rotation_relative): {
            m_mode = ModifyMode::movement;
            star::core::logging::info("Set mode: movement");
            break;
        }
        }

        m_switchMode = false;
    }

    if (m_triggerScreenshot)
    {
        TriggerSimUpdate(d.getCmdBus(), *m_volume, *m_mainScene->getCamera(), m_skyboxController);
        // triggerScreenshot(d);
        m_flipScreenshotState = false;
        m_triggerScreenshot = false;
    }

    if (m_updateDebugCubes)
    {
        placeDebugCubes(m_mainScene->getCamera()->getForwardVector(), m_mainScene->getCamera()->getPosition());
    }

    updateTransmittanceViz(*m_mainScene->getCamera());
}

void InteractiveApplication::shutdown(star::core::device::DeviceContext &ctx)
{
    this->Application::shutdown(ctx);

    auto cmd = star::command::SaveSceneState();
    ctx.begin().set(cmd).submit();
}

void InteractiveApplication::initListeners(star::core::device::DeviceContext &context)
{
    star::windowing::InteractivityBus::Init(&context.getEventBus(), m_winContext);

    star::windowing::HandleKeyReleasePolicy<InteractiveApplication>::init(context.getEventBus());
    star::windowing::HandleKeyPressPolicy<InteractiveApplication>::init(context.getEventBus());

    m_screenshotRegistrations.resize(context.frameTracker().getSetup().getNumUniqueTargetFramesForFinalization());
}

void InteractiveApplication::addPresentationFinalizationPhases(star::core::device::DeviceContext &context)
{
    // The overlay borrows, but never owns, the scene and volume it draws; both
    // outlive the overlay and are kept by the application.
    // The skybox library snapshot is fetched once; the overlay draws from it every frame.
    {
        star::skybox::command::GetSkyboxRegistration libraryCommand;
        context.getCmdBus().submit(libraryCommand);
        // The reply is a non-copyable view into the command, so the library is copied out here, at the query site, and
        // the overlay keeps its own values.
        const auto &library = libraryCommand.getReply();
        std::vector<star::skybox::command::SkyboxRegistration> registrations;
        if (library)
        {
            registrations.reserve(library.size());
            library.forEach([&registrations](const star::skybox::command::SkyboxRegistration &entry) {
                registrations.push_back(entry);
            });
        }
        else
        {
            star::core::logging::error("Skybox library scan failed during presentation startup: ",
                                       library.error().what());
        }

        m_guiController = GUIController(m_mainScene.get(), m_volume.get(), &this->m_skyboxController,
                                        &this->m_volumeController, std::move(registrations));
    }

    star::windowing::CreateGui createGui{*m_mainScene, [this]() { m_guiController.draw(); }};
    createGui.setFinalizationPhase(m_finalizationPhaseHandle);
    context.getCmdBus().submit(createGui);
}

void InteractiveApplication::onKeyRelease(int key, int scancode, int mods)
{
    if (key == GLFW_KEY_SPACE)
    {
        m_flipScreenshotState = true;
    }

    if (key == GLFW_KEY_X)
    {
        m_volume->getInstance().rotateRelative(star::Type::Axis::x, 90);
    }

    if (key == GLFW_KEY_C)
    {
        m_volume->getInstance().rotateRelative(star::Type::Axis::y, 90);
    }

    if (key == GLFW_KEY_Z)
    {
        m_volume->getInstance().rotateRelative(star::Type::Axis::z, 90);
    }

    if (key == GLFW_KEY_UP)
    {
        const auto pos = m_mainScene->getCamera()->getPosition();
        m_mainScene->getCamera()->setPosition(glm::vec3{pos.x, pos.y + 1.0, pos.z});
    }

    if (key == GLFW_KEY_DOWN)
    {
        const auto pos = m_mainScene->getCamera()->getPosition();
        m_mainScene->getCamera()->setPosition(glm::vec3{pos.x, pos.y - 1.0, pos.z});
    }

    const float MILES_TO_METERS = 1609.35;

    if (key == GLFW_KEY_T)
    {
        nlohmann::json d;
        d["position"] = m_mainScene->getCamera()->getPosition();
        d["forward"] = m_mainScene->getCamera()->getForwardVector();
        star::core::logging::info(d);
    }

    if (key == GLFW_KEY_RIGHT)
    {
        m_mainScene->getCamera()->rotateGlobal(star::Type::Axis::y, 1.0);
    }

    if (key == GLFW_KEY_LEFT)
    {
        m_mainScene->getCamera()->rotateRelative(star::Type::Axis::y, -1.0);
    }

    if (key == GLFW_KEY_L)
    {
        std::cout << "Setting fog type to: Linear" << std::endl;
        m_volume->setFogType(Fog::Type::sLinear);
    }

    if (key == GLFW_KEY_K)
    {
        std::cout << "Setting fog type to: Ray Marched" << std::endl;
        m_volume->setFogType(Fog::Type::sMarched);
    }

    if (key == GLFW_KEY_J)
    {
        std::cout << "Setting fog type to: Exponential" << std::endl;
        m_volume->setFogType(Fog::Type::sExponential);
    }

    if (key == GLFW_KEY_H)
    {
        std::cout << "Setting fog type to: Nano Bounding Box" << std::endl;
        m_volume->setFogType(Fog::Type::sNanoBoundingBox);
    }

    if (key == GLFW_KEY_G)
    {
        std::cout << "Setting fog type to: NANO Surface" << std::endl;
        m_volume->setFogType(Fog::Type::sNanoSurface);
    }

    if (key == GLFW_KEY_O)
    {
        glm::vec3 newScale = static_cast<const star::StarObject *>(m_volume.get())->getInstance(0).getScale();
        newScale.x += 1.0f;
        newScale.y += 1.0f;
        newScale.z += 1.0f;

        m_volume->getInstance(0).setScale(newScale);
    }

    if (key == GLFW_KEY_Y)
    {
        m_actDir[star::Type::Axis::x] = false;
    }

    if (key == GLFW_KEY_U)
    {
        m_actDir[star::Type::Axis::y] = false;
    }

    if (key == GLFW_KEY_I)
    {
        m_actDir[star::Type::Axis::z] = false;
    }

    if (key == GLFW_KEY_P)
    {
        m_switchMode = true;
    }

    if (key == GLFW_KEY_M)
    {
        m_invAct = !m_invAct;
    }

    if (key == GLFW_KEY_SPACE)
    {
        m_actDir[0] = false;
        m_actDir[1] = false;
        m_actDir[2] = false;
    }

    if (key == GLFW_KEY_V)
    {
        m_updateDebugCubes = true;
    }
}

void InteractiveApplication::onKeyPress(int key, int scancode, int mods)
{
    if (key == GLFW_KEY_Y)
    {
        m_actDir[star::Type::Axis::x] = true;
    }

    if (key == GLFW_KEY_U)
    {
        m_actDir[star::Type::Axis::y] = true;
    }

    if (key == GLFW_KEY_I)
    {
        m_actDir[star::Type::Axis::z] = true;
    }
}

void InteractiveApplication::initImageOutputDir(star::core::CommandBus &bus)
{
    m_imageOutputDir =
        std::filesystem::path(star::common::strings::GetStartTime() + "_pid" + star::common::strings::GetPID());
}

void InteractiveApplication::triggerScreenshot(star::core::device::DeviceContext &context)
{
    const auto &frameTracker = context.frameTracker();

    const std::string name =
        "Test" + std::to_string(context.frameTracker().getCurrent().getGlobalFrameCounter()) + ".png";
    const auto path = (std::filesystem::path(m_imageOutputDir) / name).string();

    const size_t index = static_cast<size_t>(frameTracker.getCurrent().getFinalTargetImageIndex());
    auto *render = m_mainScene->getPhase(m_finalizationPhaseHandle);

    // submit screenshot processing
    const auto *targetRecord = context.getImageManager().get(render->getRenderTargets().colorHandles()[index]);
    assert(targetRecord != nullptr && targetRecord->getTexture() != nullptr);
    context.getEventBus().emit(star::event::TriggerScreenshot(
        *targetRecord->getTexture(), path, render->getCommandBuffer(), m_screenshotRegistrations[index]));

    triggerImageRecord(context, name);
}

std::shared_ptr<star::StarCamera> InteractiveApplication::createMainCamera(star::core::device::DeviceContext &context)
{
    auto camera = star::windowing::BasicCamera::Builder()
                      .setWidth(context.getEngineResolution().width)
                      .setHeight(context.getEngineResolution().height)
                      .setHorizontalFieldOfView(90.0f)
                      .setNearClippingPlaneDistance(0.5f)
                      .setFarClippingPlaneDistance(25000.0f)
                      .setMovementSpeed(m_interactiveConfig.cameraMovementSpeed)
                      .setSensitivity(m_interactiveConfig.cameraSensitivity)
                      .buildShared();

    camera->init(context.getEventBus());
    return camera;
}

std::unique_ptr<star::core::renderer::IRenderPhaseProvider> InteractiveApplication::createMainRenderer(
    star::core::device::DeviceContext &context, std::vector<std::shared_ptr<star::StarObject>> objects,
    std::shared_ptr<star::StarCamera> camera)
{
    vk::SwapchainKHR swapchain{VK_NULL_HANDLE};
    context.getEventBus().emit(star::windowing::event::RequestSwapChainFromService{swapchain});

    return std::make_unique<star::windowing::SwapChainRenderPhaseProvider>(m_winContext, std::move(swapchain), context,
                                                                           objects, m_mainLight, camera);
}

star::Handle InteractiveApplication::getFinalizationCommandBuffer()
{
    return m_mainScene->getPhase(m_finalizationPhaseHandle)->getCommandBuffer();
}

#endif

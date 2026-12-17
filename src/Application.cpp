#include "Application.hpp"

#include "DeclareDependentPasses.hpp"
#include "OffscreenRenderPhase.hpp"
#include "OffscreenRenderPhaseProvider.hpp"
#include "command/image_metrics/GetTransferCopyPass.hpp"
#include "command/image_metrics/RegisterVolumeRecordInfo.hpp"
#include "command/image_metrics/TriggerCapture.hpp"
#include "command/sim_controller/CheckIfDone.hpp"
#include "renderer/finalization/HeadlessPhaseProvider.hpp"
#include "util/Distance.hpp"

#include <star_terrain/rendering/TerrainShadowRenderPhaseProvider.hpp>
#include <starlight/ShaderResolver.hpp>
#include <starlight/command/CreateLight.hpp>
#include <starlight/command/CreateObject.hpp>
#include <starlight/command/SaveSceneState.hpp>
#include <starlight/command/command_order/TriggerPass.hpp>
#include <starlight/command/detail/create_object/DeferredObjCreation.hpp>
#include <starlight/command/headless_render_result_write/GetFileNameForFrame.hpp>
#include <starlight/command/headless_render_result_write/GetSetOutputDir.hpp>
#include <starlight/common/ConfigFile.hpp>
#include <starlight/core/Exceptions.hpp>
#include <starlight/core/logging/LoggingFactory.hpp>
#include <starlight/debug/DebugPrimitives.hpp>
#include <starlight/primitive/CubeObject.hpp>
#include <starlight/virtual/StarCamera.hpp>

#include "util/VolumePath.hpp"

#include <star_common/helper/StringHelpers.hpp>

#include <star_volume/command/GetVDBRegistration.hpp>

#include <string>
#include <utility>

using namespace star;

static std::pair<std::string, std::string> ResolveVolumeRegistration(star::core::CommandBus &bus,
                                                                     const std::string &volumeName)
{
    const auto entryPaths = [&volumeName](const star::volume::command::VDBRegistration &entry) {
        if (!entry.error.empty())
            STAR_THROW("Failed to resolve volume '" + volumeName + "': " + entry.error);
        return std::make_pair(entry.getDisplayName(), entry.getSourceFilePath().string());
    };

    {
        star::volume::command::GetVDBRegistration lookup{star::volume::command::ByDisplayName{volumeName}};
        bus.submit(lookup);
        const auto &reply = lookup.getReply();
        if (!reply)
            STAR_THROW("Failed to resolve volume '" + volumeName + "': " + std::string{reply.error().what()});
        if (!reply.empty())
            return entryPaths(reply.front());
    }

    {
        star::volume::command::GetVDBRegistration lookup{
            star::volume::command::ByVolumePath{std::filesystem::path{volumeName}}};
        bus.submit(lookup);
        const auto &reply = lookup.getReply();
        if (!reply)
            STAR_THROW("Failed to resolve volume '" + volumeName + "': " + std::string{reply.error().what()});
        if (reply.empty())
            STAR_THROW("Failed to resolve volume '" + volumeName + "': unknown volume library entry");
        return entryPaths(reply.front());
    }
}

static void TriggerSubmissionOfTerrainDraw(star::core::device::manager::ManagerCommandBuffer &mgrCmdBuff,
                                           const star::core::CommandBus &cmdBus, const star::common::FrameTracker &ft,
                                           const OffscreenRenderPhase &offscreenPhase) noexcept
{
    const size_t ii = static_cast<size_t>(ft.getCurrent().getFrameInFlightIndex());
    const auto &c = offscreenPhase.getCommandBuffer();

    star::command_order::TriggerPass trigger;
    trigger.setTimelineSemaphore(offscreenPhase.getTimelineSemaphores()[ii])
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

    const auto value = volume.getRenderer().getTimelineSignalValue(ft);

    cmdBus.submit(star::command_order::TriggerPass()
                      .setPass(volume.getRenderer().getCommandBuffer())
                      .setTimelineSemaphore(volume.getRenderer().getTimelineSemaphores()[ii])
                      .setSignalValue(value));
}

std::vector<std::shared_ptr<star::StarObject>> Application::parseSceneObjects(
    star::core::device::DeviceContext &context, std::shared_ptr<star::StarCamera> camera,
    const std::string &terrainPath)
{
    assert(m_loaderFn);
    assert(m_skyboxContext && "loadScene() must create the skybox conversion cache before loading objects");

    std::vector<std::shared_ptr<star::StarObject>> objects;
    const std::filesystem::path mediaPath{star::ConfigFile::getSetting(star::Config_Settings::mediadirectory)};

    auto desc = m_loaderFn(context, mediaPath, terrainPath, m_volumeOptions.enableTransmittanceMapDebug,
                           m_volumeOptions.aggressiveTerrainTextureLoading, m_volumeOptions.forceFlatTerrains,
                           m_volumeOptions.enableTerrainFilteringToSimulationBounds, *camera);

    // The shadow-cast terrain is kept separate from the color object list so it
    // can be routed to the terrain shadow render phase instead of the offscreen
    // color phase.
    m_shadowTerrain = desc.getShadowObject();

    objects.reserve(desc.getCount());
    for (uint32_t i{0}; i < desc.getCount(); i++)
    {
        auto *sqComponent = desc.getCubeComponent(i);
        auto *transmittanceVizComponent = desc.getTransmittanceVizComponent(i);
        auto obj = desc.getObject(i);
        if (obj)
        {
            objects.push_back(std::move(obj));
        }
        else if (transmittanceVizComponent != nullptr)
        {
            const std::filesystem::path vizShaderDir = std::filesystem::path{"shaders"} / "transmittanceViz";

            star::ShaderResolver cellResolver =
                star::ShaderResolver::Builder{context.getCmdBus()}
                    .setShader(star::Shader_Stage::vertex, (vizShaderDir / "transmittanceCell.vert").string())
                    .setShader(star::Shader_Stage::fragment, (vizShaderDir / "transmittanceCell.frag").string())
                    .build();

            const std::array<int, 3> windowSize = transmittanceVizComponent->windowSize;
            auto cells = star::debug::CreateCube(
                context, std::move(transmittanceVizComponent->cubeInfos), cellResolver,
                star::primitive::CubeObject::OptionalRenderingOverrides{.topology = vk::PrimitiveTopology::eLineList});

            // The first placement happens on the first updateTransmittanceViz(), once the fog
            // volume bounds (the fit target) are available.
            m_transmittanceViz.emplace(cells, windowSize);
            objects.push_back(std::move(cells));
        }
        else if (sqComponent != nullptr)
        {
            // make starlight object
            auto &cubeInfos = sqComponent->cubeInfos;
            // duplicate colors
            const size_t currentSize{cubeInfos.size()};
            cubeInfos.reserve(currentSize * 2);
            for (size_t i{0}; i < currentSize; i++)
            {
                cubeInfos.push_back(cubeInfos[i]);
            }

            const std::filesystem::path cubeShaderDir = std::filesystem::path{"shaders"} / "debugCube";
            star::ShaderResolver cubeResolver =
                star::ShaderResolver::Builder{context.getCmdBus()}
                    .setShader(star::Shader_Stage::vertex, (cubeShaderDir / "debugCube.vert").string())
                    .setShader(star::Shader_Stage::fragment, (cubeShaderDir / "debugCube.frag").string())
                    .build();
            auto cube = star::debug::CreateCube(context, sqComponent->cubeInfos, cubeResolver);
            m_debugCubeInfo = std::make_optional(
                DebugCubeInfo{.debugCube = cube, .numUniqueCubes = sqComponent->numberOfDebugSquares});

            placeDebugCubes(camera->getForwardVector(), camera->getPosition());
            objects.push_back(std::move(cube));
        }
    }

    // The skybox is created here, not by the scene loader, so the controller is the single owner of skybox creation.
    // It joins the renderable object list like any other object, and the controller keeps the same object for later
    // material swaps.
    objects.push_back(m_skyboxController.createSkybox(context, *m_skyboxContext));

    m_loaderFn = nullptr;

    return objects;
}

Application::Application(LoaderFn objectLoader, std::string terrainPath, std::string volumeName,
                         VolumeRenderingOptions volumeOptions)
    : m_loaderFn(std::move(objectLoader)), m_terrainDir(std::move(terrainPath)), m_volumeName(std::move(volumeName)),
      m_screenshotRegistrations(), m_debugCubeInfo(), m_mainScene(nullptr), m_volume(), m_mainLight(),
      m_volumeOptions(volumeOptions)
{
}

std::shared_ptr<star::StarScene> Application::loadScene(star::core::device::DeviceContext &context)
{
    initImageOutputDir(context.getCmdBus());
    initListeners(context);

    // Per-device skybox conversion cache. Must exist before the scene loader runs, and it must be destroyed while
    // the device is alive (see Application::shutdown).
    if (!m_skyboxContext)
        m_skyboxContext = std::make_unique<star::skybox::SkyboxContext>(context);

    auto camera = createMainCamera(context);

    std::vector<std::shared_ptr<star::StarObject>> allObjects;
    {
        star::command::CreateLight lCmd = star::command::CreateLight().setName("sun");
        context.getCmdBus().submit(lCmd);

        auto [addResult, light] = lCmd.getReply().get();
        m_mainLight = light;
        if (addResult == star::command::create_light::fail)
        {
            m_mainLight->emplace_back(Application::CreateMainLight({0.0, 4.0, 0.0}));
        }
    }

    uint8_t numInFlight;
    {
        int framesInFlight = std::stoi(star::ConfigFile::getSetting(star::Config_Settings::frames_in_flight));
        star::common::casts::SafeCast<int, uint8_t>(framesInFlight, numInFlight);
    }

    {
        auto terrainObjects = parseSceneObjects(context, camera, m_terrainDir);
        for (auto &object : terrainObjects)
        {
            allObjects.emplace_back(object);
        }
        if (m_shadowTerrain)
        {
            allObjects.emplace_back(m_shadowTerrain);
        }

        auto offscreenProvider =
            std::make_unique<OffscreenRenderPhaseProvider>(context, std::move(terrainObjects), m_mainLight, camera);
        m_offscreenFrameData = offscreenProvider->getFrameData();

        const uint32_t width = context.getEngineResolution().width;
        const uint32_t height = context.getEngineResolution().height;
        std::vector<star::Handle> globalInfos(numInFlight);
        std::vector<star::Handle> lightInfos(numInFlight);

        const size_t &fNumFramesInFlight =
            static_cast<const size_t &>(context.frameTracker().getSetup().getNumFramesInFlight());

        {
            // The volume NAME stays the user-provided identity string (unique
            // name, metrics); the library registration resolves the source file.
            const auto resolvedVolume = ResolveVolumeRegistration(context.getCmdBus(), m_volumeName);
            const std::string volumeDisplayName = resolvedVolume.first;
            const std::string volumeSourceFilePath = resolvedVolume.second;

            // Media-relative candidates: the shader compile worker resolves
            // them (as-is -> media-relative -> exe-relative).
            const std::filesystem::path screenShaderDir = std::filesystem::path{"shaders"} / "screenWithTexture";

            star::ShaderResolver volumeResolver =
                star::ShaderResolver::Builder{context.getCmdBus()}
                    .setShader(star::Shader_Stage::vertex, (screenShaderDir / "screenWithTexture.vert").string())
                    .setShader(star::Shader_Stage::fragment, (screenShaderDir / "screenWithTexture.frag").string())
                    .build();

            auto cmd = star::command::CreateObject::Builder()
                           .setLoader(std::make_unique<star::command::create_object::DeferredObjCreation>(
                               [&, volumeSourceFilePath, volumeDisplayName, fNumFramesInFlight, camera, width, height](
                                   star::core::device::DeviceContext &loadedContext, star::ShaderResolver &resolver) {
                                   return std::make_shared<Volume>(loadedContext, volumeSourceFilePath,
                                                                   volumeDisplayName, fNumFramesInFlight, camera, width,
                                                                   height, m_offscreenFrameData, resolver);
                               }))
                           .setShaderResolver(std::move(volumeResolver))
                           .setUniqueName(m_volumeName)
                           .build();

            context.begin().set(cmd).submit();
            m_volume = std::dynamic_pointer_cast<Volume>(cmd.getReply().get());
            allObjects.emplace_back(cmd.getReply().get());

            context.getCmdBus().submit(image_metrics::RegisterVolumeRecordInfo().setVolumeName(m_volumeName));

            // thread the transfer-neighbor handle and the initial fog config into the
            // volume provider before it is handed to the scene. The phase is not built
            // until prepRender, so build() applies these to the phase then.
            {
                image_metrics::GetTransferCopyPass getTransferCopyPassCmd;
                context.getCmdBus().submit(getTransferCopyPassCmd);
                m_volume->getProvider().setTransferNeighborHandle(
                    getTransferCopyPassCmd.getReply().get().commandBuffer);
            }
            m_volume->getProvider().getFogInfo().marchedInfo.defaultDensity = 0.0f;
            m_volume->getProvider().getFogInfo().marchedInfo.stepSizeDist = 150.0f;
            m_volume->getProvider().getFogInfo().marchedInfo.stepSizeDist_light = 300.0f;
            m_volume->getProvider().getFogInfo().marchedInfo.setSigmaAbsorption(0.001f);
            m_volume->getProvider().getFogInfo().marchedInfo.setSigmaScattering(0.005f);
            m_volume->getProvider().getFogInfo().marchedInfo.setLightPropertyDirG(0.9f);
            m_volume->getProvider().setFogType(Fog::Type::sLinear);
            m_volume->getProvider().getFogInfo().linearInfo.nearDist = 0.01f;
            m_volume->getProvider().getFogInfo().linearInfo.farDist = 16000.0f;
            m_volume->getProvider().getFogInfo().expFogInfo.density = 0.6f;
            m_volume->getProvider().getFogInfo().marchedInfo.setColorTransparencyCutoff(0.000001f);
            m_volume->getProvider().getFogInfo().marchedInfo.setDistanceTransparencyCutoff(0.000001f);
            m_volume->getProvider().getFogInfo().marchedInfo.setDensityMultiplier(0.1f);
        }

        // Fit the sun shadow window to the fog volume's world AABB instead of the main camera's view
        {
            uint8_t numFramesInFlightForVolumeInfo = 0;
            star::common::casts::SafeCast<size_t, uint8_t>(fNumFramesInFlight, numFramesInFlightForVolumeInfo);
            m_fogVolumeInfo = std::make_shared<FogVolumeInfoController>(*m_volume, numFramesInFlightForVolumeInfo);
        }

        std::vector<std::shared_ptr<star::StarObject>> objects{m_volume};

        auto mainRendererProvider = createMainRenderer(context, objects, camera);
        m_mainScene = std::make_shared<star::StarScene>(
            star::star_scene::makeWaitForAllObjectsReadyPolicy(std::move(allObjects)), camera);

        m_offscreenPhaseHandle = m_mainScene->addProvider(std::move(offscreenProvider), context);

        // The skybox is rendered in the offscreen phase; attach that pass so a later selection can register its
        // transfer waits and one-shot setup on it. The skybox object itself was created by the controller during
        // parseSceneObjects().
        if (auto *offscreenPhase = m_mainScene->getPhase(m_offscreenPhaseHandle); offscreenPhase != nullptr)
            m_skyboxController.attachSkybox(context, offscreenPhase->getCommandBuffer());

        auto terrainShadowProvider = std::make_unique<star::terrain::TerrainShadowRenderPhaseProvider>(
            context, m_mainLight, std::vector<std::shared_ptr<star::StarObject>>{m_shadowTerrain},
            m_offscreenPhaseHandle, true, star::Command_Buffer_Order_Index::second, m_fogVolumeInfo.get());
        m_terrainShadowPhaseHandle = m_mainScene->addProvider(std::move(terrainShadowProvider), context);
        DeclareDependentPasses::Builder(context.getEventBus(), context.getCmdBus())
            .setConsumer(
                [this]() -> star::Handle { return this->m_volume->getRenderer().getCommandBuffer(); }) // volume
            .setProducer([this]() -> star::Handle {
                return m_mainScene->getPhase(this->m_terrainShadowPhaseHandle)->getCommandBuffer();
            }) // terrain
            .build();

        m_volume->getProvider().setOffscreenPhaseHandle(m_offscreenPhaseHandle);
        m_volume->getProvider().setShadowTerrainPhaseHandle(m_terrainShadowPhaseHandle);
        m_volumePhaseHandle = m_mainScene->addProvider(m_volume->takePhaseProvider(), context);
        m_volume->setVolumePhase(m_mainScene.get(), m_volumePhaseHandle);
        m_finalizationPhaseHandle = m_mainScene->addProvider(std::move(mainRendererProvider), context);

        // Presentation-only phases (e.g. the ImGui overlay) need the built
        // finalization phase, so they are queued only once its handle is known.
        addPresentationFinalizationPhases(context);
    }

    DeclareDependentPasses::Builder(context.getEventBus(), context.getCmdBus())
        .setConsumer([this]() -> star::Handle { return this->m_volume->getRenderer().getCommandBuffer(); }) // volume
        .setProducer([this]() -> star::Handle {
            return m_mainScene->getPhase(m_offscreenPhaseHandle)->getCommandBuffer();
        }) // terrain
        .build();

    DeclareDependentPasses::Builder(context.getEventBus(), context.getCmdBus())
        .setConsumer(
            [this]() -> star::Handle { return getFinalizationCommandBuffer(); }) // final square screen renderer
        .setProducer([this]() -> star::Handle { return m_volume->getRenderer().getCommandBuffer(); }) // volume
        .build();

    return m_mainScene;
}

void Application::shutdown(star::core::device::DeviceContext &context)
{
    auto cmd = star::command::SaveSceneState();
    context.begin().set(cmd).submit();

    // Unsubscribe before the device's event bus is cleaned up.
    m_skyboxController.detachSkybox(context.getEventBus());

    // Destroy before the DeviceContext: the context owns the skybox conversion's raw layouts. StarEngine drains all
    // pending one-shot setup and cleans the scene before calling shutdown(), so nothing can still free into this pool.
    m_skyboxContext.reset();
}

void Application::submitPasses(star::core::device::DeviceContext &context)
{
    auto &cmdBus = context.getCmdBus();
    TriggerSubmissionOfCompute(cmdBus, context.getSemaphoreManager(), context.getEventBus(), *m_volume,
                               context.frameTracker());
    TriggerSubmissionOfTerrainDraw(
        context.getManagerCommandBuffer().m_manager, context.getCmdBus(), context.frameTracker(),
        static_cast<const OffscreenRenderPhase &>(*m_mainScene->getPhase(m_offscreenPhaseHandle)));

    // The owning pass is triggered now and the phases have not run yet, so a swap submitted here is prepared and
    // recorded by this frame's offscreen pass and captures a live retirement gate.

    if (m_skyboxContext != nullptr)
        m_skyboxController.apply(context, *m_skyboxContext);
}

void Application::initImageOutputDir(star::core::CommandBus &bus)
{
    m_imageOutputDir =
        std::filesystem::path(star::common::strings::GetStartTime() + "_pid" + star::common::strings::GetPID());
    // Submit by lvalue: the rvalue overload is rejected for reply-carrying
    // commands (the reply would be destroyed with the temporary).
    auto cmd = star::headless_render_result_write::GetSetOutputDir::Builder().setSetDir(m_imageOutputDir).build();
    bus.submit(cmd);
}

void Application::frameUpdate(star::core::SystemContext &context)
{
    auto &d = context.getAllDevices().getData()[0];
    bool updatedSim = !CheckIfControllerIsDone(d.getCmdBus());
    if (updatedSim)
    {
        const auto result = TriggerSimUpdate(d.getCmdBus(), *m_volume, *m_mainScene->getCamera(), m_skyboxController);
        if (m_debugCubeInfo.has_value() && result.cameraViewDirection)
            placeDebugCubes(m_mainScene->getCamera()->getForwardVector(), m_mainScene->getCamera()->getPosition());

        updateTransmittanceViz(*m_mainScene->getCamera());
    }

    submitPasses(d);

    if (updatedSim)
    {
        auto cmd = star::headless_render_result_write::GetFileNameForFrame();
        d.begin().set(cmd).submit();
        triggerImageRecord(d, cmd.getReply().get());
    }
}

void Application::placeDebugCubes(const glm::vec3 &direction, const glm::vec3 &startPosition)
{
    assert(m_debugCubeInfo && "Debug cubes object was never registered");

    constexpr float degPerStep = 3.0f;

    // duplicate cubes in opposite directions
    glm::vec3 scale{20.0f, 20000.0f, 20.0f};
    for (uint8_t i{0}; i < 2; i++)
    {
        glm::vec3 offset{};
        glm::vec3 rotAxis = i == 0 ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0, -1.0, 0.0);
        float rotDeg = degPerStep;

        for (uint8_t j{0}; j < m_debugCubeInfo.value().numUniqueCubes; j++)
        {
            const glm::quat rotQuat = glm::angleAxis(glm::radians(rotDeg), rotAxis);
            const glm::vec3 rotForward = rotQuat * direction;
            const float distance = util::mileToMeters(j + 1);
            offset = {rotForward.x * distance, rotForward.y * distance, rotForward.z * distance};

            auto &instance =
                m_debugCubeInfo.value().debugCube->getInstance(i * m_debugCubeInfo.value().numUniqueCubes + j);
            instance.setPosition(startPosition + offset);
            instance.setScale(scale);

            rotDeg += degPerStep;
        }
    }
}

void Application::updateTransmittanceViz(const star::StarCamera &camera)
{
    if (!m_transmittanceViz.has_value() || m_fogVolumeInfo == nullptr)
        return;

    const star::terrain::rendering::BoundsDefinition volumeBounds = m_fogVolumeInfo->getShadowWindowBounds();

    // The terrain shadow camera is driven by the first scene light (ShadowCameraController), so
    // use the same direction to keep the visualization in sync with the precompute it mirrors.
    glm::vec3 lightDirection{0.0f, -1.0f, 0.0f};
    if (m_mainLight != nullptr && !m_mainLight->empty())
        lightDirection = m_mainLight->front().getDirection();

    m_transmittanceViz->update(camera, TransmittanceMapVisualDebugController::PlacementInputs::FromCamera(
                                           camera, lightDirection, volumeBounds));
}

void Application::setHeadlessServiceOutputDir(star::core::device::DeviceContext &context) const
{
    auto cmd = star::headless_render_result_write::GetSetOutputDir::Builder().setSetDir(m_imageOutputDir).build();

    context.getCmdBus().submit(cmd);
}

std::unique_ptr<star::core::renderer::IRenderPhaseProvider> Application::createMainRenderer(
    star::core::device::DeviceContext &context, std::vector<std::shared_ptr<star::StarObject>> objects,
    std::shared_ptr<star::StarCamera> camera)
{
    return std::make_unique<renderer::finalization::HeadlessPhaseProvider>(
        context, std::move(objects), m_offscreenFrameData, vk::PipelineStageFlagBits::eAllCommands);
}

star::Handle Application::getFinalizationCommandBuffer()
{
    return m_mainScene->getPhase(m_finalizationPhaseHandle)->getCommandBuffer();
}

std::shared_ptr<star::StarCamera> Application::createMainCamera(star::core::device::DeviceContext &context)
{
    return std::make_shared<star::StarCamera>(context.getEngineResolution().width, context.getEngineResolution().height,
                                              90.0f, 1.0f, 25000.0f);
}

void Application::triggerImageRecord(star::core::device::DeviceContext &context, const std::string &targetImageFileName)
{

    const std::string outputFilePath = (m_imageOutputDir / targetImageFileName).string();
    context.getCmdBus().submit(image_metrics::TriggerCapture{outputFilePath, m_skyboxController.getActiveSkyboxInfo(),
                                                             m_mainLight->front(), *m_volume,
                                                             *m_mainScene->getCamera()});
}

sim_controller::UpdateStatus Application::TriggerSimUpdate(star::core::CommandBus &cmd, Volume &volume,
                                                           star::StarCamera &camera, SkyboxController &skyboxController)
{
    sim_controller::TriggerUpdate trigger(volume, camera, skyboxController);
    cmd.submit(trigger);

    return trigger.getReply().get();
}

bool Application::CheckIfControllerIsDone(star::core::CommandBus &cmd)
{
    sim_controller::CheckIfDone check;
    cmd.submit(check);
    return check.getReply().get();
}

star::Light Application::CreateMainLight(glm::vec3 position)
{
    return star::Light()
        .setPosition(std::move(position))
        .setType(star::Type::Light::directional)
        .setAmbient({1.0f, 1.0f, 1.0f})
        .setLuminance(20)
        .setDirection({0.0f, -1.0f, 0.0f});
}
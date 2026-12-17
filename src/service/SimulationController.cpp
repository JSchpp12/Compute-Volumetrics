#include "service/SimulationController.hpp"

#include "SkyboxController.hpp"
#include "Volume.hpp"
#include "service/detail/simulation_controller/CameraController.hpp"
#include "service/detail/simulation_controller/camera_controller/Circle.hpp"
#include "util/FieldOfView.hpp"

#include <star_skybox/command/GetSkyboxRegistration.hpp>
#include <starlight/service/InitParameters.hpp>
#include <starlight/virtual/StarCamera.hpp>

#include <cassert>
#include <exception>
#include <optional>
#include <string>
#include <utility>
#include <variant>

SimulationControllerService SimulationControllerService::Make(std::filesystem::path controllerFilePath)
{
    return SimulationControllerService{service::simulation_controller::SimulationFactory{std::move(controllerFilePath)},
                                       service::simulation_controller::LoggingSkyboxStageFailurePolicy{}};
}

SimulationControllerService SimulationControllerService::Make(std::filesystem::path controllerFilePath,
                                                              std::shared_ptr<bool> doneFlag)
{
    return SimulationControllerService{service::simulation_controller::SimulationFactory{std::move(controllerFilePath)},
                                       service::simulation_controller::ThrowingSkyboxStageFailurePolicy{},
                                       std::move(doneFlag)};
}

SimulationControllerService::SimulationControllerService(
    service::simulation_controller::SimulationFactory factory,
    service::simulation_controller::SkyboxStageFailurePolicySelector policy)
    : m_factory(std::move(factory)), m_onTriggerUpdate(*this), m_onListenForDone(*this), m_onGetCameraInfo(*this),
      m_onGetSelectedVolume(*this), m_skyboxFailurePolicy(std::move(policy))
{
}

SimulationControllerService::SimulationControllerService(
    service::simulation_controller::SimulationFactory factory,
    service::simulation_controller::SkyboxStageFailurePolicySelector policy, std::shared_ptr<bool> doneFlag)
    : m_factory(std::move(factory)), m_onTriggerUpdate(*this), m_onListenForDone(*this), m_onGetCameraInfo(*this),
      m_onGetSelectedVolume(*this), m_doneFlag(std::move(doneFlag)), m_skyboxFailurePolicy(std::move(policy))
{
}

SimulationControllerService::SimulationControllerService(SimulationControllerService &&other)
    : m_factory(std::move(other.m_factory)), m_sequence(std::move(other.m_sequence)), m_cmd(other.m_cmd),
      m_doneFlag(other.m_doneFlag), m_skyboxFailurePolicy(std::move(other.m_skyboxFailurePolicy)),
      m_onTriggerUpdate(*this), m_onListenForDone(*this), m_onGetCameraInfo(*this), m_onGetSelectedVolume(*this)
{
    if (m_cmd != nullptr)
    {
        other.cleanupListeners(*m_cmd);
        initListeners(*m_cmd);
    }
}

SimulationControllerService &SimulationControllerService::operator=(SimulationControllerService &&other)
{
    if (this != &other)
    {
        m_factory = std::move(other.m_factory);
        m_sequence = std::move(other.m_sequence);
        m_cmd = other.m_cmd;
        m_doneFlag = other.m_doneFlag;
        m_skyboxFailurePolicy = std::move(other.m_skyboxFailurePolicy);

        if (m_cmd != nullptr)
        {
            other.cleanupListeners(*m_cmd);
            initListeners(*m_cmd);
        }
    }

    return *this;
}

void SimulationControllerService::initListeners(star::core::CommandBus &cmdBus)
{
    m_onTriggerUpdate.init(cmdBus);
    m_onListenForDone.init(cmdBus);
    m_onGetCameraInfo.init(cmdBus);
    m_onGetSelectedVolume.init(cmdBus);
}

void SimulationControllerService::cleanupListeners(star::core::CommandBus &cmdBus)
{
    m_onTriggerUpdate.cleanup(cmdBus);
    m_onListenForDone.cleanup(cmdBus);
    m_onGetCameraInfo.cleanup(cmdBus);
    m_onGetSelectedVolume.cleanup(cmdBus);
}

service::simulation_controller::SimulationSequence &SimulationControllerService::sequence()
{
    assert(m_sequence.has_value() && "Simulation sequence requested before init()");
    return *m_sequence;
}

void SimulationControllerService::onTriggerUpdate(sim_controller::TriggerUpdate &cmd)
{
    auto &simulations = sequence();
    auto result = simulations.update();

    apply(cmd.volume, cmd.camera, result.values);

    if (result.stageStarted && result.skybox.has_value())
    {
        // One-time resolution per stage start: the command bus maps the run's skybox display
        // name to its library handle; the app-owned controller only ever sees handles.
        assert(m_cmd != nullptr && "Command bus should have been registered during setInitParameters");
        star::skybox::command::GetSkyboxRegistration lookup{
            star::skybox::command::ByDisplayName{result.skybox.value()}};
        m_cmd->submit(lookup);
        const auto &registrations = lookup.getReply();
        if (!registrations)
        {
            std::visit([&](auto &policy) { policy.onLookupError(*result.skybox, registrations.error().what()); },
                       m_skyboxFailurePolicy);
        }
        else if (registrations.empty())
        {
            std::visit([&](auto &policy) { policy.onNoMatch(*result.skybox); }, m_skyboxFailurePolicy);
        }
        else
        {
            cmd.skyboxController.request(registrations.front().handle);
        }
    }

    if (result.stageDone)
        simulations.prepareNext();

    if (m_doneFlag && result.sequenceDone)
    {
        *m_doneFlag = true;
    }

    sim_controller::UpdateStatus status;
    status.stageStarted = result.stageStarted;
    status.stageDone = result.stageDone;
    status.cameraLocation =
        result.values.camera.position.has_value() || result.values.camera.heightAboveGround.has_value();
    status.cameraViewDirection =
        result.values.camera.viewDirection.has_value() || result.values.camera.rotateRelativeYDegrees.has_value();
    status.fogParameters = result.values.hasFogParameters();
    cmd.getReply().set(status);
}

void SimulationControllerService::apply(Volume &volume, star::StarCamera &camera,
                                        const service::simulation_controller::SimulationValues &values)
{
    if (values.camera.position)
        camera.setPosition(*values.camera.position);
    if (values.camera.heightAboveGround)
    {
        const auto current = camera.getPosition();
        camera.setPosition({current.x, current.y + *values.camera.heightAboveGround, current.z});
    }
    if (values.camera.viewDirection)
        camera.setForwardVector(*values.camera.viewDirection);
    if (values.camera.rotateRelativeYDegrees)
        camera.rotateRelative(star::Type::Axis::y, *values.camera.rotateRelativeYDegrees);

    if (values.fogType)
        volume.getRenderer().setFogType(*values.fogType);

    auto &fogInfo = volume.getRenderer().getFogInfo();
    if (values.linear)
    {
        const service::simulation_controller::LinearFogValues &linear = values.linear.value();
        fogInfo.linearInfo.nearDist = linear.nearDist;
        fogInfo.linearInfo.farDist = linear.farDist;
    }
    if (values.exponential)
    {
        const service::simulation_controller::ExpFogValues &exponential = values.exponential.value();
        fogInfo.expFogInfo.density = exponential.density;
    }
    if (values.marched)
    {
        const service::simulation_controller::MarchedFogValues &marched = values.marched.value();
        auto &marchedInfo = fogInfo.marchedInfo;
        marchedInfo.defaultDensity = marched.defaultDensity;
        marchedInfo.stepSizeDist = marched.stepSizeDist;
        marchedInfo.stepSizeDist_light = marched.stepSizeDistLight;
        marchedInfo.setLightPropertyDirG(marched.lightPropertyDirG);
        marchedInfo.setSigmaAbsorption(marched.sigmaAbsorption);
        marchedInfo.setSigmaScattering(marched.sigmaScattering);
        marchedInfo.setDensityMultiplier(marched.densityMultiplier);
        marchedInfo.setColorTransparencyCutoff(marched.colorTransparencyCutoff);
        marchedInfo.setDistanceTransparencyCutoff(marched.distanceTransparencyCutoff);
        marchedInfo.setLightExtinctionScale(marched.lightExtinctionScale);
    }
}

void SimulationControllerService::setInitParameters(star::service::InitParameters &params)
{
    m_cmd = &params.commandBus;
}

void SimulationControllerService::shutdown()
{
    assert(m_cmd != nullptr);
    cleanupListeners(*m_cmd);
}

void SimulationControllerService::init()
{
    assert(m_cmd && "Command bus should have been registered during setInitParams");

    initListeners(*m_cmd);
    m_sequence.emplace(m_factory.build(*m_cmd));
}

void SimulationControllerService::onCheckIfDone(sim_controller::CheckIfDone &cmd) const
{
    cmd.getReply().set(isDone());
}

void SimulationControllerService::onGetSimulationCameraInfo(sim_controller::GetSimulationCameraInfo &cmd)
{
    cmd.getReply().set(sequence().getCameraInfo());
}

void SimulationControllerService::onGetSelectedVolume(sim_controller::GetSelectedVolume &cmd)
{
    const auto fail = [&cmd](std::string message) {
        cmd.getReply().set(sim_controller::SelectedVolumeResult{std::unexpect, std::move(message)});
    };

    if (!m_sequence.has_value())
    {
        fail("Simulation controller sequence was not initialized");
        return;
    }

    try
    {
        cmd.getReply().set(sim_controller::SelectedVolumeResult{sequence().getSelectedVolume()});
    }
    catch (const std::exception &e)
    {
        fail(e.what());
    }
    catch (...)
    {
        fail("Unknown error resolving the simulation controller volume");
    }
}

bool SimulationControllerService::isDone() const
{
    return m_sequence.has_value() && m_sequence->isComplete();
}

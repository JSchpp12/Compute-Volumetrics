#include "service/SimulationController.hpp"

#include "Volume.hpp"
#include "service/detail/simulation_controller/CameraController.hpp"
#include "service/detail/simulation_controller/camera_controller/Circle.hpp"
#include "util/FieldOfView.hpp"

#include <starlight/core/logging/LoggingFactory.hpp>
#include <starlight/service/InitParameters.hpp>

#include <cassert>
#include <utility>

SimulationControllerService SimulationControllerService::Make(std::filesystem::path controllerFilePath)
{
    return SimulationControllerService{
        service::simulation_controller::SimulationFactory{std::move(controllerFilePath)}};
}

SimulationControllerService SimulationControllerService::Make(std::filesystem::path controllerFilePath,
                                                              std::shared_ptr<bool> doneFlag)
{
    return SimulationControllerService{service::simulation_controller::SimulationFactory{std::move(controllerFilePath)},
                                       std::move(doneFlag)};
}

SimulationControllerService::SimulationControllerService(service::simulation_controller::SimulationFactory factory)
    : m_factory(std::move(factory)), m_onTriggerUpdate(*this), m_onListenForDone(*this), m_onGetCameraInfo(*this)
{
}

SimulationControllerService::SimulationControllerService(service::simulation_controller::SimulationFactory factory,
                                                         std::shared_ptr<bool> doneFlag)
    : m_factory(std::move(factory)), m_onTriggerUpdate(*this), m_onListenForDone(*this), m_onGetCameraInfo(*this),
      m_doneFlag(std::move(doneFlag))
{
}

SimulationControllerService::SimulationControllerService(SimulationControllerService &&other)
    : m_factory(std::move(other.m_factory)), m_sequence(std::move(other.m_sequence)), m_cmd(other.m_cmd),
      m_doneFlag(other.m_doneFlag), m_onTriggerUpdate(*this), m_onListenForDone(*this), m_onGetCameraInfo(*this)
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
}

void SimulationControllerService::cleanupListeners(star::core::CommandBus &cmdBus)
{
    m_onTriggerUpdate.cleanup(cmdBus);
    m_onListenForDone.cleanup(cmdBus);
    m_onGetCameraInfo.cleanup(cmdBus);
}

service::simulation_controller::SimulationSequence &SimulationControllerService::sequence()
{
    assert(m_sequence.has_value() && "Simulation sequence requested before init()");
    return *m_sequence;
}

void SimulationControllerService::onTriggerUpdate(sim_controller::TriggerUpdate &cmd)
{
    auto &simulations = sequence();
    auto status = simulations.update(cmd.volume, cmd.camera);

    if (m_doneFlag && simulations.isComplete())
    {
        *m_doneFlag = true;
    }

    cmd.getReply().set(status);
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

bool SimulationControllerService::isDone() const
{
    return m_sequence.has_value() && m_sequence->isComplete();
}

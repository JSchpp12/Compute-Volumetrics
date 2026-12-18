#pragma once

#include "command/sim_controller/CheckIfDone.hpp"
#include "command/sim_controller/GetSelectedVolume.hpp"
#include "command/sim_controller/GetSimulationCameraInfo.hpp"
#include "command/sim_controller/TriggerUpdate.hpp"
#include "service/detail/simulation_controller/SimulationFactory.hpp"
#include "service/detail/simulation_controller/SimulationSequence.hpp"
#include "service/detail/simulation_controller/SkyboxStageFailurePolicy.hpp"

#include <starlight/policy/command/ListenFor.hpp>
#include <starlight/service/InitParameters.hpp>
#include <starlight/virtual/StarCamera.hpp>

#include <filesystem>
#include <memory>
#include <optional>

template <typename T>
using ListenForTriggerUpdate =
    star::policy::command::ListenFor<T, sim_controller::TriggerUpdate, sim_controller::trigger_update::GetTypeName,
                                     &T::onTriggerUpdate>;

template <typename T>
using ListenForCheckIfDone =
    star::policy::command::ListenFor<T, sim_controller::CheckIfDone, sim_controller::check_if_done::GetTypeName,
                                     &T::onCheckIfDone>;

template <typename T>
using ListenForCameraInfo = star::policy::command::ListenFor<T, sim_controller::GetSimulationCameraInfo,
                                                             sim_controller::get_simulation_camera_info::GetTypeName,
                                                             &T::onGetSimulationCameraInfo>;

template <typename T>
using ListenForSelectedVolume =
    star::policy::command::ListenFor<T, sim_controller::GetSelectedVolume,
                                     sim_controller::get_selected_volume::GetTypeName, &T::onGetSelectedVolume>;

namespace star
{
namespace core
{
class WorkerPool;
} // namespace core

namespace job
{
class TaskManager;
} // namespace job

namespace service
{
struct InitParameters;
} // namespace service
} // namespace star

class SimulationControllerService
{
  public:
    /// @brief Builds a service that reads and plays the controller file at `controllerFilePath`, selecting the
    /// log-and-continue reaction when a stage's skybox lookup fails. Chosen for interactive runs.
    [[nodiscard]] static SimulationControllerService Make(std::filesystem::path controllerFilePath);
    /// @brief As above, and sets `doneFlag` once the whole simulation sequence completes. Chosen for headless
    /// runs: the reaction to a failed skybox lookup is to abort the trigger.
    [[nodiscard]] static SimulationControllerService Make(std::filesystem::path controllerFilePath,
                                                          std::shared_ptr<bool> doneFlag);

    SimulationControllerService(const SimulationControllerService &) = delete;
    SimulationControllerService &operator=(const SimulationControllerService &) = delete;
    SimulationControllerService(SimulationControllerService &&);
    SimulationControllerService &operator=(SimulationControllerService &&);
    ~SimulationControllerService() = default;

    void init();

    void setInitParameters(star::service::InitParameters &params);

    void negotiateWorkers(star::core::WorkerPool &pool, star::job::TaskManager &tm)
    {
    }

    void shutdown();

    void onTriggerUpdate(sim_controller::TriggerUpdate &cmd);

    void onCheckIfDone(sim_controller::CheckIfDone &cmd) const;

    void onGetSimulationCameraInfo(sim_controller::GetSimulationCameraInfo &cmd);

    void onGetSelectedVolume(sim_controller::GetSelectedVolume &cmd);

    bool isDone() const;

  private:
    /// @brief Writes the values a sequence update produced into the volume and the camera.
    static void apply(Volume &volume, star::StarCamera &camera,
                      const service::simulation_controller::SimulationValues &values);

    explicit SimulationControllerService(service::simulation_controller::SimulationFactory factory,
                                         service::simulation_controller::SkyboxStageFailurePolicySelector policy);
    explicit SimulationControllerService(service::simulation_controller::SimulationFactory factory,
                                         service::simulation_controller::SkyboxStageFailurePolicySelector policy,
                                         std::shared_ptr<bool> doneFlag);

    service::simulation_controller::SimulationFactory m_factory;
    std::optional<service::simulation_controller::SimulationSequence> m_sequence;
    star::core::CommandBus *m_cmd = nullptr;
    std::shared_ptr<bool> m_doneFlag = nullptr;
    service::simulation_controller::SkyboxStageFailurePolicySelector m_skyboxFailurePolicy;
    ListenForTriggerUpdate<SimulationControllerService> m_onTriggerUpdate;    ListenForCheckIfDone<SimulationControllerService> m_onListenForDone;
    ListenForCameraInfo<SimulationControllerService> m_onGetCameraInfo;
    ListenForSelectedVolume<SimulationControllerService> m_onGetSelectedVolume;

    service::simulation_controller::SimulationSequence &sequence();
    void initListeners(star::core::CommandBus &cmdBus);
    void cleanupListeners(star::core::CommandBus &cmdBus);
};
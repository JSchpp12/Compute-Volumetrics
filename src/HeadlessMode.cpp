#include "HeadlessMode.hpp"

#ifndef STAR_ENABLE_PRESENTATION
#include "Application.hpp"
#include "config/AppConfigLoader.hpp"
#include "loader/SceneLoaders.hpp"
#include "policy/EngineExitOnFlag.hpp"
#include "service/ImageMetricManager.hpp"
#include "service/SimulationController.hpp"

#include <star_skybox/service/SkyboxFileService.hpp>
#include <star_terrain/service/TerrainFileService.hpp>
#include <star_volume/service/VDBFileService.hpp>
#include <starlight/StarEngine.hpp>
#include <starlight/policy/DefaultEngineInitPolicy.hpp>
#include <starlight/policy/DefaultEngineLoopPolicy.hpp>
#include <starlight/service/EngineServicesFactory.hpp>
#include <starlight/service/MaterialService.hpp>

#include <memory>
#include <optional>
#include <utility>

int HeadlessMode::run(std::unique_ptr<config::AppConfigInfo> cfg)
{
    using loop = star::policy::DefaultEngineLoopPolicy;
    using exit = EngineExitOnFlag;
    std::shared_ptr<bool> controllerSequenceDone = std::make_shared<bool>(false);

    Application application = cfg->enableDistanceMarkers
                                  ? Application(&loader::DebugSceneLoader, cfg->terrainDir, cfg->volumeName,
                                                {cfg->enableCutoffHighlighting, cfg->enableTransmittanceMapDebug,
                                                 cfg->aggressiveTerrainTextureLoading, cfg->forceFlatTerrains,
                                                 cfg->enableTerrainFilteringToSimulationBounds})
                                  : Application(&loader::ReleaseSceneLoader, cfg->terrainDir, cfg->volumeName,
                                                {cfg->enableCutoffHighlighting, cfg->enableTransmittanceMapDebug,
                                                 cfg->aggressiveTerrainTextureLoading, cfg->forceFlatTerrains,
                                                 cfg->enableTerrainFilteringToSimulationBounds});

    auto engineServices = star::service::EngineServicesFactory::createDefault(true);
    engineServices.add(star::service::Service{service::ImageMetricManager{}});
    engineServices.add(
        star::service::Service{star::service::MaterialService{star::service::MaterialService::FailureMode::Terminate}});
    engineServices.add(
        star::service::Service{SimulationControllerService::Make(cfg->simControllerPath, controllerSequenceDone)});
    engineServices.add(star::service::Service{star::skybox::service::SkyboxFileService{}});
    engineServices.add(star::service::Service{star::terrain::service::TerrainFileService{cfg->terrainDir}});
    engineServices.add(star::service::Service{star::volume::service::VDBFileService{}});

    auto init = star::policy::DefaultEngineInitPolicy{engineServices, {}, cfg->overrideRenderingDevice};

    auto engine = star::StarEngine<star::policy::DefaultEngineInitPolicy, loop, exit>(
        std::move(init), loop{}, exit{controllerSequenceDone}, application);

    config::AppConfigLoader::LogConfig(*cfg);
    cfg = nullptr;

    engine.run();

    return 0;
}
#endif

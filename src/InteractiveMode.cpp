#include "InteractiveMode.hpp"

#ifdef STAR_ENABLE_PRESENTATION

#include "InteractiveApplication.hpp"
#include "config/AppConfigLoader.hpp"
#include "loader/SceneLoaders.hpp"
#include "service/ImageMetricManager.hpp"
#include "service/SimulationController.hpp"

#include <star_skybox/service/SkyboxFileService.hpp>
#include <star_terrain/service/TerrainFileService.hpp>
#include <star_volume/service/VDBFileService.hpp>
#include <star_windowing/policy/EngineExitPolicy.hpp>
#include <star_windowing/policy/EngineInitPolicy.hpp>
#include <star_windowing/policy/EngineMainLoopPolicy.hpp>
#include <star_windowing/service/EngineServicesFactory.hpp>
#include <starlight/StarEngine.hpp>
#include <starlight/service/EngineServicesFactory.hpp>
#include <starlight/service/MaterialService.hpp>

#include <memory>
#include <utility>

int InteractiveMode::run(std::unique_ptr<config::AppConfigInfo> cfg)
{
    using win_exit = star::windowing::EngineExitPolicy;
    using win_loop = star::windowing::EngineMainLoopPolicy;

    star::windowing::WindowingContext winContext;

    auto engineServices = star::service::EngineServicesFactory::createDefault(false);
    star::windowing::EngineServicesFactory::addDefaultServices(engineServices, winContext);
    engineServices.add(star::service::Service{service::ImageMetricManager{}});
    engineServices.add(
        star::service::Service{star::service::MaterialService{star::service::MaterialService::FailureMode::Rollback}});
    engineServices.add(star::service::Service{SimulationControllerService::Make(std::move(cfg->simControllerPath))});
    engineServices.add(star::service::Service{star::skybox::service::SkyboxFileService{}});
    engineServices.add(star::service::Service{star::terrain::service::TerrainFileService{cfg->terrainDir}});
    engineServices.add(star::service::Service{star::volume::service::VDBFileService{}});

    star::windowing::EngineInitPolicy windowInit{winContext, engineServices, cfg->overrideRenderingDevice};
    win_loop windowLoop{winContext};
    win_exit windowExit{winContext};

    InteractiveApplication application =
        cfg->enableDistanceMarkers
            ? InteractiveApplication(&loader::DebugSceneLoader, cfg->terrainDir, cfg->volumeName, &winContext,
                                     {cfg->enableCutoffHighlighting, cfg->enableTransmittanceMapDebug,
                                      cfg->aggressiveTerrainTextureLoading, cfg->forceFlatTerrains,
                                      cfg->enableTerrainFilteringToSimulationBounds},
                                     cfg->interactiveConfig)
            : InteractiveApplication(&loader::ReleaseSceneLoader, cfg->terrainDir, cfg->volumeName, &winContext,
                                     {cfg->enableCutoffHighlighting, cfg->enableTransmittanceMapDebug,
                                      cfg->aggressiveTerrainTextureLoading, cfg->forceFlatTerrains,
                                      cfg->enableTerrainFilteringToSimulationBounds},
                                     cfg->interactiveConfig);

    auto engine = star::StarEngine<star::windowing::EngineInitPolicy, win_loop, win_exit>(
        std::move(windowInit), std::move(windowLoop), std::move(windowExit), application);

    config::AppConfigLoader::LogConfig(*cfg);
    cfg = nullptr;
    engine.run();

    return 0;
}

#endif

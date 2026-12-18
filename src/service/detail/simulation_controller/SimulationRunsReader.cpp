#include "service/detail/simulation_controller/SimulationRunsReader.hpp"

#include "service/detail/simulation_controller/FogEnabler.hpp"
#include "service/detail/simulation_controller/FogEnabler_json.hpp"
#include "service/detail/simulation_controller/SimulationBounds.hpp"
#include "service/detail/simulation_controller/camera_controller/Circle.hpp"
#include "service/detail/simulation_controller/camera_controller/Circle_json.hpp"
#include "util/Math.hpp"
#include <star_volume/struct/FogInfo_json.hpp>

#include <star_volume/io/VDBLibraryEntryReader.hpp>
#include <star_volume/io/VDBLibraryReader.hpp>
#include <starlight/common/helpers/FileHelpers.hpp>
#include <starlight/core/Exceptions.hpp>
#include <starlight/core/json/glm_json.hpp>
#include <starlight/util/io/SearchPolicy.hpp>

#include <nlohmann/json.hpp>

#include <cassert>
#include <exception>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using nlohmann::json;

namespace service::simulation_controller
{

static std::filesystem::path ResolveVolumesDirectory(const std::filesystem::path &configured)
{
    const std::filesystem::path candidate = configured.empty() ? std::filesystem::path{"volumes"} : configured;
    const auto resolved = star::io::resolvePath(candidate, star::io::PathKind::directory);
    if (!resolved)
        STAR_THROW("Failed to resolve volume library directory '" + candidate.string() +
                   "': " + resolved.error().toString());
    return *resolved;
}

static sim_controller::SelectedVolumeInfo ResolveSelectedVolume(const std::filesystem::path &volumesDirectory,
                                                                const std::string &selection)
{
    star::volume::io::VDBLibraryReader libraryReader;
    auto scanFuture = libraryReader.getFuture();
    libraryReader(volumesDirectory);
    auto scanResult = scanFuture.get();
    if (!scanResult)
        STAR_THROW("Failed to resolve volume '" + selection + "': " + scanResult.error());

    const auto &entries = *scanResult;
    const auto *match = static_cast<const star::volume::io::VDBLibraryScanEntry *>(nullptr);

    for (const auto &entry : entries)
    {
        if (entry.displayName == selection)
        {
            match = &entry;
            break;
        }
    }

    const std::filesystem::path selectionPath{selection};
    if (match == nullptr)
    {
        for (const auto &entry : entries)
        {
            if (entry.volumeRootPath == selectionPath)
            {
                match = &entry;
                break;
            }
        }
    }

    if (match == nullptr)
    {
        const std::string selectedFilename = selectionPath.filename().string();
        for (const auto &entry : entries)
        {
            if (entry.volumeRootPath.filename().string() == selectedFilename)
            {
                match = &entry;
                break;
            }
        }
    }

    if (match == nullptr)
        STAR_THROW("Failed to resolve volume '" + selection + "': unknown volume library entry");

    star::volume::io::VDBLibraryEntryReader entryReader;
    auto entryFuture = entryReader.getFuture();
    entryReader(match->volumeRootPath);
    try
    {
        const star::volume::io::VDBLibrary library = entryFuture.get();
        return sim_controller::SelectedVolumeInfo{match->displayName, library.sourceFilePath};
    }
    catch (const std::exception &e)
    {
        STAR_THROW("Failed to resolve volume '" + selection + "': " + e.what());
    }
}

static star::volume::LinearFogInfo CalcSteps(const star::volume::LinearFogInfo &start,
                                             const star::volume::LinearFogInfo &stop)
{
    return {util::CalcDiff(start.nearDist, stop.nearDist), util::CalcDiff(start.farDist, stop.farDist)};
}

static star::volume::ExpFogInfo CalcSteps(const star::volume::ExpFogInfo &start, const star::volume::ExpFogInfo &stop)
{
    return {util::CalcDiff(start.visibilityDistance, stop.visibilityDistance)};
}

static star::volume::MarchedFogInfo CalcSteps(const star::volume::MarchedFogInfo &start,
                                              const star::volume::MarchedFogInfo &stop)
{
    return {util::CalcDiff(start.defaultDensity, stop.defaultDensity),
            util::CalcDiff(start.getSigmaAbsorption(), stop.getSigmaAbsorption()),
            util::CalcDiff(start.getSigmaScattering(), stop.getSigmaScattering()),
            util::CalcDiff(start.getLightPropertyDirG(), stop.getLightPropertyDirG()),
            util::CalcDiff(start.stepSizeDist, stop.stepSizeDist),
            util::CalcDiff(start.stepSizeDist_light, stop.stepSizeDist_light),
            util::CalcDiff(start.getDensityMultiplier(), stop.getDensityMultiplier()),
            util::CalcDiff(start.getColorTransparencyCutoff(), stop.getColorTransparencyCutoff()),
            util::CalcDiff(start.getDistanceTransparencyCutoff(), stop.getDistanceTransparencyCutoff()),
            util::CalcDiff(start.getLightExtinctionScale(), stop.getLightExtinctionScale()),
            util::CalcDiff(start.getShadowBias(), stop.getShadowBias())};
}

static SimulationSteps CalculateSimSteps(const SimulationBounds &bounds)
{
    SimulationSteps steps;

    steps.numSteps = bounds.numSteps;
    steps.start = bounds.start;
    steps.fogInfoChanges.linearInfo = CalcSteps(bounds.start.linearInfo, bounds.stop.linearInfo);
    steps.fogInfoChanges.expFogInfo = CalcSteps(bounds.start.expFogInfo, bounds.stop.expFogInfo);
    steps.fogInfoChanges.marchedInfo = CalcSteps(bounds.start.marchedInfo, bounds.stop.marchedInfo);

    return steps;
}

static std::vector<SimulationData> LoadBoundsInfoFromFile(const std::filesystem::path &path)
{
    SimulationData data;
    std::vector<SimulationData> definitions;

    auto require = [](const json &j, std::string_view key, const std::filesystem::path &path) {
        if (!j.contains(key))
            STAR_THROW(std::string{"Missing required field '"} + std::string{key} + "' in " + path.string());
    };

    try
    {
        std::ifstream is(path, std::ios::binary);
        if (is)
        {
            json j;
            is >> j;

            SimulationBounds bounds;
            require(j, "startData", path);
            bounds.start = j["startData"];
            require(j, "stopData", path);
            bounds.stop = j["stopData"];

            require(j, "camera_controller_type", path);
            std::string type = j["camera_controller_type"].get<std::string>();
            if (type == "circle")
            {
                require(j, "circle_controller_settings", path);
                camera_controller::Circle circle;
                camera_controller::from_json(j["circle_controller_settings"], circle);

                data.cameraController = CameraController(std::move(circle));
            }
            else
            {
                STAR_THROW("Invalid controller type: " + type);
            }

            require(j, "numSteps", path);
            bounds.numSteps = j["numSteps"];

            data.steps = CalculateSimSteps(bounds);
            require(j, "initial_camera_height_above_ground", path);
            data.initialCameraHeightAboveGround = j["initial_camera_height_above_ground"].get<int>();
            if (j.contains("start_camera_position"))
                data.startCameraPosition = j["start_camera_position"].get<glm::vec3>();

            require(j, "enabled_fog_types", path);
            from_json(j["enabled_fog_types"], data.fogStatus);

            require(j, "selected_volume", path);
            data.selectedVolume.displayName = j["selected_volume"].get<std::string>();
            if (data.selectedVolume.displayName.empty())
                STAR_THROW("Controller file selects no volume: " + path.string());

            require(j, "selected_skyboxes", path);
            const std::vector<std::string> skyboxes = j["selected_skyboxes"].get<std::vector<std::string>>();
            if (skyboxes.empty())
                STAR_THROW("Controller file selects no skyboxes: " + path.string());

            // Each selected skybox becomes its own simulation run in the sequence.
            definitions.reserve(skyboxes.size());
            for (const std::string &skybox : skyboxes)
            {
                SimulationData definition = data;
                definition.selectedSkybox = skybox;
                definitions.push_back(std::move(definition));
            }
        }
    }
    catch (const nlohmann::json::out_of_range &ex)
    {
        std::ostringstream oss;
        oss << "Missing field in " << path << ": " << ex.what();
        STAR_THROW(oss.str());
    }
    catch (const nlohmann::json::type_error &ex)
    {
        std::ostringstream oss;
        oss << "Type error in " << path << ": " << ex.what();
        STAR_THROW(oss.str());
    }
    catch (const std::exception &ex)
    {
        std::ostringstream oss;
        oss << "Failed to parse json file for SimulationData" << std::endl
            << "File: " << path << std::endl
            << "Error: " << ex.what();
        STAR_THROW(oss.str());
    }

    return definitions;
}

SimulationRunsReader::SimulationRunsReader(std::filesystem::path volumesDirectory)
    : m_payload(std::make_unique<Payload>(Payload{.volumesDirectory = std::move(volumesDirectory), .result = {}}))
{
}

int SimulationRunsReader::operator()(const std::filesystem::path &filePath)
{
    assert(filePath.extension() == ".json" && "Requested file is not an expected json file");

    try
    {
        const auto volumesDirectory = ResolveVolumesDirectory(m_payload->volumesDirectory);
        std::vector<SimulationData> definitions = LoadBoundsInfoFromFile(filePath);

        SimulationRuns runs;
        if (!definitions.empty())
        {
            const auto selectedVolume =
                ResolveSelectedVolume(volumesDirectory, definitions.front().selectedVolume.displayName);
            runs.reserve(definitions.size());
            for (SimulationData &definition : definitions)
            {
                definition.selectedVolume = selectedVolume;
                runs.emplace_back(std::move(definition));
            }
        }
        m_payload->result.set_value(std::move(runs));
    }
    catch (...)
    {
        // The worker policy does not catch task exceptions, so deliver the failure through the future.
        m_payload->result.set_exception(std::current_exception());
    }

    return 0;
}
} // namespace service::simulation_controller

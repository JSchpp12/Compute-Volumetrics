#include <gtest/gtest.h>

#include "service/detail/simulation_controller/SimulationRunsReader.hpp"

#include <starlight/job/tasks/IOTask.hpp>

#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace
{
namespace fs = std::filesystem;

struct TempDirectory
{
    TempDirectory()
    {
        const auto stamp = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        m_path = fs::temp_directory_path() / ("star_sim_runs_reader_test_" + std::to_string(stamp) + "_" +
                                              std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        fs::create_directories(m_path);
    }

    ~TempDirectory()
    {
        std::error_code ec;
        fs::remove_all(m_path, ec);
    }

    fs::path m_path;
};

void WriteFile(const fs::path &path, std::string_view content)
{
    std::ofstream stream(path, std::ios::binary);
    stream << content;
}

constexpr std::string_view ValidController = R"({
  "numSteps": 3,
  "initial_camera_height_above_ground": 10,
  "enabled_fog_types": { "linear": true, "exponential": false, "marched": false },
  "camera_controller_type": "circle",
  "circle_controller_settings": {
    "num_camera_positions": 2,
    "rotation_degree_per_tick": 90.0,
    "start_camera_direction": { "x": 0.0872, "y": 0, "z": 0.9962 }
  },
  "selected_volume": "demo_1",
  "selected_skyboxes": ["autumn_field_puresky_4k"],
  "startData": {},
  "stopData": {}
})";

/// Runs the reader through the same payload path the app uses and returns its future.
std::future<service::simulation_controller::SimulationRuns> RunReader(const fs::path &filePath)
{
    const auto volumesDirectory = filePath.parent_path() / "volumes";
    fs::create_directories(volumesDirectory / "demo_1");
    WriteFile(volumesDirectory / "demo_1" / "data.vdb", "");

    service::simulation_controller::SimulationRunsReader reader{volumesDirectory};
    auto future = reader.getFuture();

    auto payload = star::job::tasks::io::ReadPayload<service::simulation_controller::SimulationRunsReader>{
        .filePath = filePath, .readFunction = std::move(reader)};
    payload();

    return future;
}
} // namespace

TEST(SimulationRunsReader, BuildsOneRunFromAValidFile)
{
    TempDirectory temp;
    const auto path = temp.m_path / "controller.json";
    WriteFile(path, ValidController);

    const auto runs = RunReader(path).get();

    ASSERT_EQ(runs.size(), 1u);
    EXPECT_EQ(runs.front().getSelectedVolume().displayName, "demo_1");
    EXPECT_EQ(runs.front().getSelectedVolume().sourceFilePath.filename(), "data.vdb");
    const auto info = runs.front().getCameraInfo();
    ASSERT_TRUE(info.has_value());
    EXPECT_EQ(info->numCameraPositions, 2);
    EXPECT_FLOAT_EQ(info->rotationDegreesPerTick, 90.0f);
}

TEST(SimulationRunsReader, BuildsOneRunPerSelectedSkybox)
{
    TempDirectory temp;
    const std::string_view firstSkybox = "\"autumn_field_puresky_4k\"";

    // Two selected skyboxes become two sequence items, each carrying its own skybox.
    std::string twoSkyboxConfig{ValidController};
    const auto pos = twoSkyboxConfig.find(firstSkybox);
    twoSkyboxConfig.replace(pos, firstSkybox.size(), "\"autumn_field_puresky_4k\", \"other_skybox\"");

    const auto path = temp.m_path / "controller.json";
    WriteFile(path, twoSkyboxConfig);

    const auto runs = RunReader(path).get();

    ASSERT_EQ(runs.size(), 2u);
}

TEST(SimulationRunsReader, RejectsAFileWithNoSelectedVolume)
{
    TempDirectory temp;
    const auto path = temp.m_path / "controller.json";

    std::string noVolumeConfig{ValidController};
    const auto pos = noVolumeConfig.find("\"selected_volume\": \"demo_1\",");
    ASSERT_NE(pos, std::string::npos);
    noVolumeConfig.erase(pos, std::string{"\"selected_volume\": \"demo_1\","}.size());

    WriteFile(path, noVolumeConfig);

    EXPECT_THROW(RunReader(path).get(), std::exception);
}

TEST(SimulationRunsReader, RejectsAnEmptySelectedVolume)
{
    TempDirectory temp;
    const auto path = temp.m_path / "controller.json";

    std::string emptyVolumeConfig{ValidController};
    const auto pos = emptyVolumeConfig.find("\"demo_1\"");
    ASSERT_NE(pos, std::string::npos);
    emptyVolumeConfig.replace(pos, std::string_view{"\"demo_1\""}.size(), "\"\"");

    WriteFile(path, emptyVolumeConfig);

    EXPECT_THROW(RunReader(path).get(), std::exception);
}

TEST(SimulationRunsReader, RejectsAFileWithNoSelectedSkyboxes)
{
    TempDirectory temp;
    const auto path = temp.m_path / "controller.json";
    WriteFile(path, ValidController);

    std::string noSkyboxConfig{ValidController};
    const auto pos = noSkyboxConfig.find("\"autumn_field_puresky_4k\"");
    noSkyboxConfig.replace(pos, std::string_view{"\"autumn_field_puresky_4k\""}.size(), "");

    WriteFile(path, noSkyboxConfig);

    EXPECT_THROW(RunReader(path).get(), std::exception);
}

TEST(SimulationRunsReader, DeliversParseFailureThroughTheFuture)
{
    TempDirectory temp;
    const auto path = temp.m_path / "invalid.json";
    WriteFile(path, "{}");

    service::simulation_controller::SimulationRunsReader reader;
    auto future = reader.getFuture();

    auto payload = star::job::tasks::io::ReadPayload<service::simulation_controller::SimulationRunsReader>{
        .filePath = path, .readFunction = std::move(reader)};

    // The worker does not catch exceptions, so the reader must always satisfy the promise.
    EXPECT_NO_THROW(payload());
    EXPECT_THROW(future.get(), std::exception);
}

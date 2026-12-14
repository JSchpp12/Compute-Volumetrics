#include <gtest/gtest.h>

#include <star_terrain/io/TerrainLibraryEntryReader.hpp>
#include <star_terrain/io/TerrainLibraryReader.hpp>

#include <starlight/job/tasks/IOTask.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
namespace fs = std::filesystem;

struct TempDirectory
{
    TempDirectory()
    {
        const auto stamp = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        m_path = fs::temp_directory_path() / ("star_terrain_library_test_" + std::to_string(stamp) + "_" +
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

void WriteFile(const fs::path &path, std::string_view content = {})
{
    std::ofstream stream(path, std::ios::binary);
    stream << content;
}

star::terrain::TerrainLibraryScanResult ScanDirectory(const fs::path &directory)
{
    star::terrain::TerrainLibraryReader reader;
    auto future = reader.getFuture();

    auto payload = star::job::tasks::io::ReadPayload<star::terrain::TerrainLibraryReader>{
        .filePath = directory, .readFunction = std::move(reader), .kind = star::io::PathKind::directory};
    payload();

    return future.get();
}

std::future<star::terrain::TerrainLibrary> ReadEntry(const fs::path &terrainRoot)
{
    star::terrain::TerrainLibraryEntryReader reader;
    auto future = reader.getFuture();

    auto payload = star::job::tasks::io::ReadPayload<star::terrain::TerrainLibraryEntryReader>{
        .filePath = terrainRoot, .readFunction = std::move(reader), .kind = star::io::PathKind::directory};
    payload();

    return future;
}
} // namespace

TEST(TerrainLibraryReader, FindsOnlyHeightInfoFoldersAndSorts)
{
    TempDirectory temp;

    fs::create_directories(temp.m_path / "b");
    WriteFile(temp.m_path / "b" / "height_info.json", "{}");
    fs::create_directories(temp.m_path / "a");
    WriteFile(temp.m_path / "a" / "height_info.json", "{}");
    fs::create_directories(temp.m_path / "no_marker");
    WriteFile(temp.m_path / "file.json", "{}");

    const auto result = ScanDirectory(temp.m_path);
    ASSERT_TRUE(result.has_value()) << (result ? std::string{} : result.error());

    const auto &entries = *result;
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].displayName, "a");
    EXPECT_EQ(entries[1].displayName, "b");
    for (const auto &entry : entries)
        EXPECT_TRUE(entry.terrainRootPath.is_absolute());
}

TEST(TerrainLibraryReader, MissingDirectoryReportsError)
{
    const auto result = ScanDirectory(fs::path{"__star_missing_terrain_dir__"});
    EXPECT_FALSE(result.has_value());
}

TEST(TerrainLibraryReader, EmptyDirectoryReturnsNoEntries)
{
    TempDirectory temp;

    const auto result = ScanDirectory(temp.m_path);
    ASSERT_TRUE(result.has_value()) << (result ? std::string{} : result.error());
    EXPECT_TRUE(result->empty());
}

TEST(TerrainLibraryEntryReader, PrefersShapeJson)
{
    TempDirectory temp;
    WriteFile(temp.m_path / "height_info.json", "{}");
    WriteFile(temp.m_path / "Shape.json", "{}");

    const auto library = ReadEntry(temp.m_path).get();
    EXPECT_EQ(library.terrainShapeFile, "Shape.json");
    EXPECT_EQ(fs::path{library.terrainRootPath}.filename(), temp.m_path.filename());
}

TEST(TerrainLibraryEntryReader, FallsBackToSingleDescriptor)
{
    TempDirectory temp;
    WriteFile(temp.m_path / "height_info.json", "{}");
    WriteFile(temp.m_path / "176.json", "{}");
    WriteFile(temp.m_path / "elevation_merged_info.json", "{}");

    const auto library = ReadEntry(temp.m_path).get();
    EXPECT_EQ(library.terrainShapeFile, "176.json");
}

TEST(TerrainLibraryEntryReader, MissingDescriptorThrows)
{
    TempDirectory temp;
    WriteFile(temp.m_path / "height_info.json", "{}");

    auto future = ReadEntry(temp.m_path);
    EXPECT_THROW(future.get(), std::runtime_error);
}

TEST(TerrainLibraryEntryReader, AmbiguousDescriptorsThrow)
{
    TempDirectory temp;
    WriteFile(temp.m_path / "height_info.json", "{}");
    WriteFile(temp.m_path / "a.json", "{}");
    WriteFile(temp.m_path / "b.json", "{}");

    auto future = ReadEntry(temp.m_path);
    EXPECT_THROW(future.get(), std::runtime_error);
}

TEST(TerrainLibraryEntryReader, MissingHeightInfoThrows)
{
    TempDirectory temp;
    WriteFile(temp.m_path / "Shape.json", "{}");

    auto future = ReadEntry(temp.m_path);
    EXPECT_THROW(future.get(), std::runtime_error);
}

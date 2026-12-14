#include <gtest/gtest.h>

#include <star_terrain/io/LibraryCart.hpp>
#include <star_terrain/io/LibraryCartReader.hpp>

#include <starlight/job/tasks/IOTask.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>

namespace
{
namespace fs = std::filesystem;

struct TempDirectory
{
    TempDirectory()
    {
        const auto stamp = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        m_path = fs::temp_directory_path() / ("star_terrain_cart_test_" + std::to_string(stamp) + "_" +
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

star::terrain::LibraryCartReadResult ReadCart(const fs::path &terrainRoot, std::string shapeFile)
{
    star::terrain::LibraryCartReader reader{std::move(shapeFile)};
    auto future = reader.getFuture();

    auto payload = star::job::tasks::io::ReadPayload<star::terrain::LibraryCartReader>{
        .filePath = terrainRoot, .readFunction = std::move(reader), .kind = star::io::PathKind::directory};
    payload();

    return future.get();
}

constexpr std::string_view kHeightInfo = R"({
    "images": [],
    "elevation_files": ["elevation_merged.tif"]
})";
} // namespace

TEST(LibraryCartReader, BuildsCartFromTerrainDirectory)
{
    TempDirectory temp;
    WriteFile(temp.m_path / "height_info.json", kHeightInfo);
    WriteFile(temp.m_path / "Shape.json", R"({"center": {"x": -133.0, "y": 56.0}, "view_distance": 18})");
    WriteFile(temp.m_path / "elevation_merged.tif");

    const auto result = ReadCart(temp.m_path, "Shape.json");
    ASSERT_TRUE(result.has_value()) << (result ? std::string{} : std::string{result.error().what()});

    const auto &cart = **result;
    EXPECT_TRUE(cart.chunks().empty());
    EXPECT_EQ(fs::path{cart.info().fullHeightFile}.filename(), "elevation_merged.tif");
    // JSON x = lon, y = lat -> internal center.x = lat = 56, center.y = lon = -133.
    EXPECT_DOUBLE_EQ(cart.info().offset.x, 56.0);
    EXPECT_DOUBLE_EQ(cart.info().offset.y, -133.0);
    EXPECT_DOUBLE_EQ(cart.info().offset.z, 0.0);
}

TEST(LibraryCartReader, MissingHeightInfoReportsError)
{
    TempDirectory temp;
    WriteFile(temp.m_path / "Shape.json", R"({"center": {"x": 0, "y": 0}, "view_distance": 1})");
    WriteFile(temp.m_path / "elevation_merged.tif");

    const auto result = ReadCart(temp.m_path, "Shape.json");
    EXPECT_FALSE(result.has_value());
}

TEST(LibraryCartReader, MalformedShapeReportsError)
{
    TempDirectory temp;
    WriteFile(temp.m_path / "height_info.json", kHeightInfo);
    WriteFile(temp.m_path / "Shape.json", "{ not json");
    WriteFile(temp.m_path / "elevation_merged.tif");

    const auto result = ReadCart(temp.m_path, "Shape.json");
    EXPECT_FALSE(result.has_value());
}

TEST(LibraryCartReader, MissingRasterReportsError)
{
    TempDirectory temp;
    WriteFile(temp.m_path / "height_info.json", kHeightInfo);
    WriteFile(temp.m_path / "Shape.json", R"({"center": {"x": 0, "y": 0}, "view_distance": 1})");

    const auto result = ReadCart(temp.m_path, "Shape.json");
    EXPECT_FALSE(result.has_value());
}

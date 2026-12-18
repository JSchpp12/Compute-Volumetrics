#pragma once

#include <filesystem>
#include <string>

namespace sim_controller
{
/// @brief Resolved volume selected by the simulation controller file.
struct SelectedVolumeInfo
{
    std::string displayName;
    std::filesystem::path sourceFilePath;
};
} // namespace sim_controller

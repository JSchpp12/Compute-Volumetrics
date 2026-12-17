#pragma once

#include "structs/SelectedVolumeInfo.hpp"

#include <star_common/IServiceCommandWithReply.hpp>

#include <expected>
#include <string>
#include <string_view>
#include <utility>

namespace sim_controller
{
namespace get_selected_volume
{
inline constexpr const char *GetTypeName()
{
    return "scGSV";
}
} // namespace get_selected_volume

using SelectedVolumeResult = std::expected<SelectedVolumeInfo, std::string>;

/// @brief Queries the volume selected by the active simulation controller file, resolved through the volume library.
struct GetSelectedVolume : public star::common::IServiceCommandWithReply<SelectedVolumeResult>
{
    static inline constexpr std::string_view GetUniqueTypeName()
    {
        return get_selected_volume::GetTypeName();
    }

    GetSelectedVolume() = default;
    explicit GetSelectedVolume(uint16_t type)
        : star::common::IServiceCommandWithReply<SelectedVolumeResult>(std::move(type))
    {
    }
};
} // namespace sim_controller

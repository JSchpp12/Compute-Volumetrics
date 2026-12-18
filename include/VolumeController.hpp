#pragma once

#include <starlight/policy/event/ListenForMaterialSwapCommitted.hpp>
#include <starlight/policy/event/ListenForMaterialSwapRolledBack.hpp>

#include <star_common/EventBus.hpp>
#include <star_common/Handle.hpp>

#include <optional>

namespace star::core::device
{
class DeviceContext;
}

class Volume;

/// @brief App-owned runtime volume selection: in-flight swap bookkeeping and pending selections.
class VolumeController
{
  public:
    VolumeController() : m_listenForRollback(*this), m_listenForCommitted(*this)
    {
    }
    ~VolumeController() = default;
    VolumeController(const VolumeController &) = delete;
    VolumeController &operator=(const VolumeController &) = delete;
    VolumeController(VolumeController &&) = delete;
    VolumeController &operator=(VolumeController &&) = delete;

    /// @brief Stores the volume whose VDB material will be swapped, the owning pass command buffer, and subscribes to
    /// swap notifications.
    void attachVolume(star::core::device::DeviceContext &context, Volume &volume,
                      const star::Handle &passCommandBuffer);

    /// @brief Unsubscribe from the device event bus (call before the DeviceContext is cleaned up).
    void detachVolume(star::common::EventBus &eventBus);

    /// @brief Applies a pending selection, if one exists.
    void apply(star::core::device::DeviceContext &context);

    /// @brief Requests a selection by library handle. The latest request wins.
    void request(star::Handle handle);

    /// @brief Restores the active entry when MaterialService rolls a swap back.
    void onMaterialSwapRolledBack(const star::event::MaterialSwapRolledBack &event, bool &keepAlive);

    /// @brief Drops a completed in-flight swap when MaterialService reports it committed.
    void onMaterialSwapCommitted(const star::event::MaterialSwapCommitted &event, bool &keepAlive);

    /// @brief Handle shown as active: the requested volume while a swap is in flight, otherwise the committed one.
    [[nodiscard]] std::optional<star::Handle> activeHandle() const noexcept
    {
        if (m_inFlight.has_value())
            return m_inFlight->requested;
        return m_committed;
    }

  private:
    /// @brief An accepted swap whose pass-readiness result has not been reported yet. At most one exists: apply() swaps
    /// only the volume's VDB material and rejects a swap while one for that material is in flight.
    struct InFlightSwap
    {
        star::Handle material;
        star::Handle requested;
    };

    /// @brief Volume whose swap was last committed. A rollback leaves it unchanged.
    std::optional<star::Handle> m_committed;
    std::optional<star::Handle> m_pending;

    Volume *m_volume{nullptr};
    star::Handle m_passCommandBuffer;
    star::common::EventBus *m_evtBus{nullptr};
    std::optional<InFlightSwap> m_inFlight;
    star::policy::event::ListenForMaterialSwapRolledBack<VolumeController> m_listenForRollback;
    star::policy::event::ListenForMaterialSwapCommitted<VolumeController> m_listenForCommitted;
};

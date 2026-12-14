#pragma once

#include <starlight/policy/event/ListenForMaterialSwapCommitted.hpp>
#include <starlight/policy/event/ListenForMaterialSwapRolledBack.hpp>

#include <star_skybox/command/SkyboxTypes.hpp>
#include <star_skybox/struct/SkyboxInfo.hpp>

#include <star_common/Handle.hpp>

#include <memory>
#include <optional>

namespace star
{
class StarObject;
}
namespace star::core::device
{
class DeviceContext;
}
namespace star::skybox
{
class SkyboxContext;
}

/// @brief App-owned runtime skybox selection: the initial object, in-flight swap bookkeeping, and
/// pending selections. Library data (names, texture paths, sidecar descriptions) resolves through
/// the skybox file service on the command bus; nothing is cached here.
class SkyboxController
{
  public:
    SkyboxController() : m_listenForRollback(*this), m_listenForCommitted(*this)
    {
    }
    ~SkyboxController() = default;
    SkyboxController(const SkyboxController &) = delete;
    SkyboxController &operator=(const SkyboxController &) = delete;
    SkyboxController(SkyboxController &&) = delete;
    SkyboxController &operator=(SkyboxController &&) = delete;

    /// @brief Creates the initial skybox object from the first library entry and caches the library registrations.
    /// @throws When the library is empty.
    std::shared_ptr<star::StarObject> createSkybox(star::core::device::DeviceContext &context,
                                                   star::skybox::SkyboxContext &skyboxContext);

    /// @brief Stores the pass that renders the skybox and subscribes to swap-rollback notifications.
    void attachSkybox(star::core::device::DeviceContext &context, const star::Handle &passCommandBuffer);

    /// @brief Unsubscribe from the device event bus (call before the DeviceContext is cleaned up).
    void detachSkybox(star::common::EventBus &eventBus);

    /// @brief Applies a pending selection, if one exists.
    void apply(star::core::device::DeviceContext &context, star::skybox::SkyboxContext &skyboxContext);

    /// @brief Requests a selection by handle. The GUI and simulation runs call this; the
    /// latest request wins.
    void request(star::Handle handle);

    /// @brief Restores the active entry when MaterialService rolls a swap back.
    void onMaterialSwapRolledBack(const star::event::MaterialSwapRolledBack &event, bool &keepAlive);

    /// @brief Drops a completed in-flight swap when MaterialService reports it committed.
    void onMaterialSwapCommitted(const star::event::MaterialSwapCommitted &event, bool &keepAlive);

    /// @brief Handle shown as active: the requested skybox while a swap is in flight, otherwise the committed one.
    [[nodiscard]] std::optional<star::Handle> activeHandle() const noexcept
    {
        if (m_inFlight.has_value())
            return m_inFlight->requested;
        return m_committed;
    }

    [[nodiscard]] const star::skybox::SkyboxInfo &getActiveSkyboxInfo() const noexcept
    {
        return m_cachedActiveInfo;
    }

  private:
    /// @brief An accepted swap whose pass-readiness result has not been reported yet. At most one exists: apply()
    /// swaps only the skybox's first material and rejects a swap while one for that material is in flight.
    struct InFlightSwap
    {
        star::Handle material;
        star::Handle requested;
        star::skybox::SkyboxInfo requestedInfo;
    };

    star::skybox::SkyboxInfo m_cachedActiveInfo;
    /// @brief Skybox whose swap was last committed. A rollback leaves it unchanged.
    std::optional<star::Handle> m_committed;
    std::optional<star::Handle> m_pending;

    std::shared_ptr<star::StarObject> m_skybox;
    star::Handle m_passCommandBuffer;
    star::common::EventBus *m_evtBus{nullptr};
    std::optional<InFlightSwap> m_inFlight;
    star::policy::event::ListenForMaterialSwapRolledBack<SkyboxController> m_listenForRollback;
    star::policy::event::ListenForMaterialSwapCommitted<SkyboxController> m_listenForCommitted;
};

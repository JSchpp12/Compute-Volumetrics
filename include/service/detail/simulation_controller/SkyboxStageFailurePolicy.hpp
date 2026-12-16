#pragma once

#include <starlight/core/Exceptions.hpp>
#include <starlight/core/logging/LoggingFactory.hpp>

#include <string>
#include <string_view>
#include <variant>

/// @brief Reaction to a stage-start skybox lookup that cannot drive a swap.
namespace service::simulation_controller
{
/// @brief Reaction contract for the two failure shapes of a stage's skybox lookup.
class SkyboxStageFailurePolicy
{
  public:
    virtual ~SkyboxStageFailurePolicy() = default;

    /// @brief The lookup's reply resolved to an error: the library could not answer the query.
    /// @param displayName the run's selected skybox display name.
    /// @param reason the lookup failure's description.
    virtual void onLookupError(const std::string &displayName, std::string_view reason) = 0;

    /// @brief The lookup resolved, but no skybox is registered under @p displayName.
    virtual void onNoMatch(const std::string &displayName) = 0;
};

/// @brief Log both failure shapes and keep the run going. Chosen for interactive runs.
class LoggingSkyboxStageFailurePolicy final : public SkyboxStageFailurePolicy
{
  public:
    void onLookupError(const std::string &displayName, std::string_view reason) override
    {
        star::core::logging::warning("Skybox swap for stage '", displayName, "' failed: ", reason);
    }

    void onNoMatch(const std::string &displayName) override
    {
        star::core::logging::warning("Skybox swap for stage '", displayName, "' failed: no matching skybox");
    }
};

/// @brief Abort the trigger update as soon as a stage's skybox cannot be swapped. Chosen for headless runs.
class ThrowingSkyboxStageFailurePolicy final : public SkyboxStageFailurePolicy
{
  public:
    void onLookupError(const std::string &displayName, std::string_view reason) override
    {
        STAR_THROW("Skybox swap for stage '" + displayName + "' failed: " + std::string{reason});
    }

    void onNoMatch(const std::string &displayName) override
    {
        STAR_THROW("Skybox swap for stage '" + displayName + "' failed: no matching skybox");
    }
};

/// @brief The policy a SimulationControllerService carries: one of the concrete reactions, held inline via
/// std::variant and fixed at construction, so the run-type choice costs no allocation or indirection.
using SkyboxStageFailurePolicySelector =
    std::variant<LoggingSkyboxStageFailurePolicy, ThrowingSkyboxStageFailurePolicy>;
} // namespace service::simulation_controller

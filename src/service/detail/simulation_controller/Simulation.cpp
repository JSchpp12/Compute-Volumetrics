#include "service/detail/simulation_controller/Simulation.hpp"

#include "util/FieldOfView.hpp"

#include <starlight/core/Exceptions.hpp>
#include <starlight/core/logging/LoggingFactory.hpp>

#include <utility>

namespace service::simulation_controller
{
Simulation::Simulation(SimulationData definition) : m_definition(std::move(definition))
{
}

SimulationValues Simulation::update()
{
    SimulationValues values;
    auto &controller = m_definition.cameraController;

    if (!m_isPrimed)
    {
        // Stage start: return the camera placement values. The configured absolute position, or
        // a height above the camera's position the SimulationController computes when applying.
        if (m_definition.startCameraPosition.has_value())
        {
            values.camera.position = m_definition.startCameraPosition.value();
        }
        else
        {
            if (m_definition.initialCameraHeightAboveGround <= 0)
            {
                STAR_THROW("Invalid initial camera height above ground provided. It must be greater than 0");
            }

            values.camera.heightAboveGround = static_cast<float>(m_definition.initialCameraHeightAboveGround);
        }

        m_progress.fogType = selectNextFogType();
        if (m_progress.fogType == Fog::Type::sCount)
        {
            STAR_THROW("Controller does not contain any valid fog types");
        }

        values.fogType = m_progress.fogType;
        values.camera.viewDirection = controller.reset().viewDirection;
        m_progress.stepCounter = 0;
        m_isPrimed = true;
    }
    else if (m_progress.stepCounter == m_definition.steps.numSteps - 1)
    {
        const bool camDone = controller.isDone().value();
        if (camDone)
        {
            m_progress.fogType = selectNextFogType();
            star::core::logging::info("Resetting camera controller");

            values.camera.viewDirection = controller.reset().viewDirection;

            if (m_progress.fogType != Fog::Type::sCount)
            {
                //  set next fog type -- circle done
                star::core::logging::info("Setting next fog type");

                values.fogType = m_progress.fogType;
                m_progress.stepCounter = 0;
            }
        }
        else
        {
            star::core::logging::info("Incrementing camera controller");

            values.camera = controller.tick();
            m_progress.stepCounter = 0;
        }
    }
    else
    {
        m_progress.stepCounter++;
    }

    float t =
        (m_progress.stepCounter > 0) ? float(m_progress.stepCounter) / float(m_definition.steps.numSteps - 1) : 0.0f;
    switch (m_progress.fogType)
    {
    case (Fog::Type::sMarched):
        values.marched = marchedValues(t);
        break;
    case (Fog::Type::sLinear):
        values.linear = linearValues(t);
        break;
    case (Fog::Type::sExponential):
        values.exponential = expValues(t);
        break;
    default:
        return values;
    }

    return values;
}

bool Simulation::isPrimed() const noexcept
{
    return m_isPrimed;
}

bool Simulation::isComplete() const noexcept
{
    // The run cannot be complete before the first update primes the fog type and camera placement.
    if (!m_isPrimed)
    {
        return false;
    }

    return m_progress.stepCounter == m_definition.steps.numSteps - 1 &&
           m_definition.cameraController.isDone().value() && selectNextFogType() == Fog::Type::sCount;
}

std::optional<CameraSweepInfo> Simulation::getCameraInfo() const noexcept
{
    const auto *circle = m_definition.cameraController.getCircleController();
    if (circle == nullptr)
    {
        return std::nullopt;
    }

    const int numCameraPositions = circle->getNumCameraPositions();
    const float rotationDegreesPerTick = circle->getRotationDegreesPerTick();
    const glm::vec3 startViewDirection = circle->getStartCameraDirection();

    return CameraSweepInfo{
        .startViewDirection = glm::dot(startViewDirection, startViewDirection) > 0.0f
                                  ? std::optional<glm::vec3>{startViewDirection}
                                  : std::nullopt,
        .startCameraPosition = m_definition.startCameraPosition,
        .numCameraPositions = numCameraPositions,
        .rotationDegreesPerTick = rotationDegreesPerTick,
        .rotationSpanDegrees = ::util::GetRotationSpanDegrees(numCameraPositions, rotationDegreesPerTick),
    };
}

const std::string &Simulation::getSelectedSkybox() const noexcept
{
    return m_definition.selectedSkybox;
}

const sim_controller::SelectedVolumeInfo &Simulation::getSelectedVolume() const noexcept
{
    return m_definition.selectedVolume;
}

Fog::Type Simulation::selectNextFogType() const
{
    auto selected = Fog::Type::sCount;
    const size_t count = static_cast<size_t>(Fog::Type::sCountOfNonDebugTypes);
    const auto &fogStatus = m_definition.fogStatus;

    for (size_t i = static_cast<size_t>(m_progress.fogType) + 1; i < count; i++)
    {
        if (fogStatus.isEnabled(static_cast<Fog::Type>(i)))
        {
            selected = static_cast<Fog::Type>(i);
            break;
        }
    }

    return selected;
}

ExpFogValues Simulation::expValues(float t) const
{
    const auto &steps = m_definition.steps;
    return ExpFogValues{.density = steps.start.expFogInfo.density + t * steps.fogInfoChanges.expFogInfo.density};
}

LinearFogValues Simulation::linearValues(float t) const
{
    const auto &steps = m_definition.steps;
    return LinearFogValues{.nearDist = steps.start.linearInfo.nearDist + t * steps.fogInfoChanges.linearInfo.nearDist,
                           .farDist = steps.start.linearInfo.farDist + t * steps.fogInfoChanges.linearInfo.farDist};
}

MarchedFogValues Simulation::marchedValues(float t) const
{
    const auto &steps = m_definition.steps;
    return MarchedFogValues{
        .defaultDensity = steps.start.marchedInfo.defaultDensity + t * steps.fogInfoChanges.marchedInfo.defaultDensity,
        .stepSizeDist = steps.start.marchedInfo.stepSizeDist + t * steps.fogInfoChanges.marchedInfo.stepSizeDist,
        .stepSizeDistLight =
            steps.start.marchedInfo.stepSizeDist_light + t * steps.fogInfoChanges.marchedInfo.stepSizeDist_light,
        .lightPropertyDirG = steps.start.marchedInfo.getLightPropertyDirG() +
                             t * steps.fogInfoChanges.marchedInfo.getLightPropertyDirG(),
        .sigmaAbsorption =
            steps.start.marchedInfo.getSigmaAbsorption() + t * steps.fogInfoChanges.marchedInfo.getSigmaAbsorption(),
        .sigmaScattering =
            steps.start.marchedInfo.getSigmaScattering() + t * steps.fogInfoChanges.marchedInfo.getSigmaScattering(),
        .densityMultiplier = steps.start.marchedInfo.getDensityMultiplier() +
                             t * steps.fogInfoChanges.marchedInfo.getDensityMultiplier(),
        .colorTransparencyCutoff = steps.start.marchedInfo.getColorTransparencyCutoff() +
                                   t * steps.fogInfoChanges.marchedInfo.getColorTransparencyCutoff(),
        .distanceTransparencyCutoff = steps.start.marchedInfo.getDistanceTransparencyCutoff() +
                                      t * steps.fogInfoChanges.marchedInfo.getDistanceTransparencyCutoff(),
        .lightExtinctionScale = steps.start.marchedInfo.getLightExtinctionScale() +
                                t * steps.fogInfoChanges.marchedInfo.getLightExtinctionScale()};
}
} // namespace service::simulation_controller

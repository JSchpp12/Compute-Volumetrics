#include "service/detail/simulation_controller/CameraController.hpp"

#include <cassert>

namespace service::simulation_controller
{
CameraController::CameraController(camera_controller::Circle controller) : m_controller(std::move(controller))
{
}

bool CameraController::operator!() const
{
    return m_controller.has_value();
}

CameraValues CameraController::tick()
{
    assert(m_controller.has_value() && "No controller has been registered");

    if (m_controller)
    {
        if (auto *c = std::get_if<service::simulation_controller::camera_controller::Circle>(&m_controller.value()))
        {
            return c->tick();
        }
    }

    return {};
}

CameraValues CameraController::reset()
{
    if (m_controller)
    {
        if (auto *c = std::get_if<service::simulation_controller::camera_controller::Circle>(&m_controller.value()))
        {
            return c->reset();
        }
    }

    return {};
}

std::optional<bool> CameraController::isDone() const
{
    if (m_controller)
    {
        if (const auto *c =
                std::get_if<service::simulation_controller::camera_controller::Circle>(&m_controller.value()))
        {
            return c->isDone();
        }
    }

    return std::nullopt;
}

const camera_controller::Circle *CameraController::getCircleController() const
{
    if (!m_controller)
    {
        return nullptr;
    }

    return std::get_if<service::simulation_controller::camera_controller::Circle>(&m_controller.value());
}

} // namespace service::simulation_controller
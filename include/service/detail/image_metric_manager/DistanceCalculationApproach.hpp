#pragma once

#include <star_volume/util/from_shader/ExponentialDistanceCalculator.hpp>
#include <star_volume/util/from_shader/LinearDistanceCalculator.hpp>
#include <star_volume/util/from_shader/RayDistanceCalculator.hpp>

#include <variant>

namespace service::image_metric_manager
{

using DistanceCalculationApproach = std::variant<star::volume::from_shader::ExponentialDistanceCalculator,
                                                 star::volume::from_shader::LinearDistanceCalculator,
                                                 star::volume::from_shader::RayDistanceCalculator>;
} // namespace service::image_metric_manager

#pragma once

namespace service::image_metric_manager
{

struct RayDistanceStats
{
    double average{0.0};
    double minimum{0.0};
    double median{0.0};
    int rayCount{0};
};
} // namespace service::image_metric_manager

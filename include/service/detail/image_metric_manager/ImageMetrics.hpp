#pragma once

#include "FogControlInfo.hpp"
#include "FogType.hpp"
#include "Volume.hpp"
#include "service/detail/image_metric_manager/ImageFilesInfo.hpp"
#include <star_volume/util/from_shader/VisibilityDistanceInfo.hpp>
#include "service/detail/image_metric_manager/VolumeInfo.hpp"

#include <star_terrain/file_data/CoverageInfo.hpp>
#include <star_terrain/rendering/TerrainRenderingType.hpp>

#include <star_skybox/struct/SkyboxInfo.hpp>

#include <starlight/common/entities/Light.hpp>

#include <string>

namespace service::image_metric_manager
{
struct ImageMetrics
{
    star::Light mainLight;
    VolumeInfo volumeInfo;
    star::volume::FogInfo controlInfo;
    glm::vec3 camPosition;
    glm::vec3 camLookDir;
    std::string terrainName;
    std::string volumeName;
    Fog::Type type;
    star::terrain::CoverageInfo terrainShapeInfo;
    star::terrain::rendering::ElevationType terrainRenderingType;
    ImageFilesInfo imageFilesInfo;
    star::skybox::SkyboxInfo skyboxInfo;
    star::volume::from_shader::VisibilityDistanceInfo distanceMetrics;
};
} // namespace service::image_metric_manager
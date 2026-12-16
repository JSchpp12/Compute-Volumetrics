#include "service/detail/image_metric_manager/FileWriteFunction.hpp"

#include "service/detail/image_metric_manager/ImageMetrics.hpp"
#include "service/detail/image_metric_manager/ImageMetrics_json.hpp"

#include <starlight/core/helper/star_object/ObjectHelpers.hpp>
#include <starlight/core/logging/LoggingFactory.hpp>

#include <fstream>

namespace service::image_metric_manager
{

FileWriteFunction::FileWriteFunction(std::shared_ptr<SharedBufferHandle> bufferHandle,
                                     DistanceCalculationApproach calculationApproach, const star::StarCamera &camera,
                                     const Volume &volume, star::Light light, std::string terrainName,
                                     star::terrain::CoverageInfo terrainShapeInfo,
                                     star::terrain::rendering::ElevationType terrainRenderingType,
                                     std::string volumeName, ImageFilesInfo imageFilesInfo,
                                     star::skybox::SkyboxInfo skyboxInfo)
    : m_data(std::make_unique<MetricWriteData>(MetricWriteData{
          std::move(bufferHandle), std::move(calculationApproach),
          ImageMetrics{.mainLight = std::move(light),
                       .volumeInfo = VolumeInfo{.position = volume.getInstance().getPosition(),
                                                .rotation = star::core::helper::star_object::ExtractRotationDegrees(
                                                    volume.getInstance().getRotationMat()),
                                                .scale = volume.getInstance().getScale()},
                       .controlInfo = volume.getRenderer().getFogInfo(),
                       .camPosition = camera.getPosition(),
                       .camLookDir = camera.getForwardVector(),
                       .distanceMetrics = {},
                       .terrainName = std::move(terrainName),
                       .volumeName = std::move(volumeName),
                       .type = volume.getRenderer().getFogType(),
                       .terrainShapeInfo = std::move(terrainShapeInfo),
                       .terrainRenderingType = terrainRenderingType,
                       .imageFilesInfo = std::move(imageFilesInfo),
                       .skyboxInfo = std::move(skyboxInfo)}}))
{
}

DistanceCalculationResult FileWriteFunction::calculateDistanceMetrics() const
{
    assert(m_data != nullptr);

    return std::visit([](const auto &calculator) { return calculator.calculate(); }, m_data->calculationApproach);
}

void FileWriteFunction::write(const std::filesystem::path &path)
{
    m_data->bufferHandle->waitForCopyToDstBufferDone();
    m_data->bufferHandle->ensureMapped();

    const auto distanceMetrics = calculateDistanceMetrics();
    if (distanceMetrics.has_value())
    {
        m_data->capturedMetricInfo.distanceMetrics = *distanceMetrics;
    }
    else
    {
        star::core::logging::error("Failed to calculate visibility distance metrics for '", path.string(),
                                   "': ", to_string(distanceMetrics.error().error()));
    }

    {
        std::ofstream out(path.string(), std::ofstream::binary);
        nlohmann::json jsonFile = m_data->capturedMetricInfo;
        out << std::setw(4) << jsonFile;
    }

    m_data->bufferHandle->ensureUnmapped();
}

int FileWriteFunction::operator()(const std::filesystem::path &filePath)
{
    write(filePath);
    return 0;
}

} // namespace service::image_metric_manager

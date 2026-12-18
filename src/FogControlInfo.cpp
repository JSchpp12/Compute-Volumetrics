#include "FogControlInfo.hpp"

#include <starlight/core/Exceptions.hpp>
#include <starlight/core/device/managers/GraphicsContainer.hpp>
#include <starlight/core/helper/queue/QueueHelpers.hpp>
#include <starlight/maker/buffer/MakeBuffer.hpp>

using star::volume::to_shader::FinalizedInfo;

std::unique_ptr<star::StarBuffers::Buffer> FogControlInfoTransfer::createStagingBuffer(
    star::core::device::StarDevice &device) const
{
    const vk::DeviceSize size = sizeof(FinalizedInfo);

    star::StarBuffers::Buffer builtBuffer;
    const auto makeResult = star::maker::buffer::MakeBuffer(device)
                                .setCreateInfo(star::Allocator::AllocationBuilder()
                                                   .setFlags(VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                                                             VMA_ALLOCATION_CREATE_MAPPED_BIT)
                                                   .setUsage(VMA_MEMORY_USAGE_AUTO)
                                                   .build(),
                                               vk::BufferCreateInfo()
                                                   .setSharingMode(vk::SharingMode::eExclusive)
                                                   .setSize(size)
                                                   .setUsage(vk::BufferUsageFlagBits::eTransferSrc),
                                               "FogControlInfo_Src")
                                .setInstanceCount(1)
                                .setInstanceSize(size)
                                .make(&builtBuffer, 1);
    if (!makeResult)
    {
        STAR_THROW("Failed to create staging buffer for fog control info: " + makeResult.error().detail);
    }

    return std::make_unique<star::StarBuffers::Buffer>(std::move(builtBuffer));
}

std::unique_ptr<star::StarBuffers::Buffer> FogControlInfoTransfer::createFinal(
    star::core::device::StarDevice &device, const std::vector<uint32_t> &transferQueueFamilyIndex) const
{
    std::vector<uint32_t> indices = {this->computeQueueFamilyIndex};
    for (const auto &index : transferQueueFamilyIndex)
        indices.push_back(index);

    const vk::DeviceSize size = sizeof(FinalizedInfo);

    star::StarBuffers::Buffer builtBuffer;
    const auto makeResult = star::maker::buffer::MakeBuffer(device)
                                .setCreateInfo(star::Allocator::AllocationBuilder()
                                                   .setFlags(VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT)
                                                   .setUsage(VMA_MEMORY_USAGE_AUTO)
                                                   .build(),
                                               vk::BufferCreateInfo()
                                                   .setSharingMode(vk::SharingMode::eConcurrent)
                                                   .setQueueFamilyIndexCount(indices.size())
                                                   .setPQueueFamilyIndices(indices.data())
                                                   .setSize(size)
                                                   .setUsage(vk::BufferUsageFlagBits::eTransferDst |
                                                             vk::BufferUsageFlagBits::eUniformBuffer),
                                               "FogControlInfo")
                                .setInstanceCount(1)
                                .setInstanceSize(size)
                                .make(&builtBuffer, 1);
    if (!makeResult)
    {
        STAR_THROW("Failed to create final buffer for fog control info: " + makeResult.error().detail);
    }

    return std::make_unique<star::StarBuffers::Buffer>(std::move(builtBuffer));
}

void FogControlInfoTransfer::writeDataToStageBuffer(star::StarBuffers::Buffer &buffer) const
{
    void *mapped = nullptr;
    buffer.map(&mapped);

    {
        FinalizedInfo info = this->calculator();
        buffer.writeToBuffer(&info, mapped, sizeof(FinalizedInfo));
    }

    buffer.flush();
    buffer.unmap();
}

void FogInfoController::prepRender(star::core::device::DeviceContext &context, uint8_t numFramesInFlight)
{
    star::ManagerController::RenderResource::Buffer::prepRender(context, numFramesInFlight);

    m_lastFogInfo.resize(numFramesInFlight);
}

std::unique_ptr<star::TransferRequest::Buffer> FogInfoController::createTransferRequest(
    star::core::device::DeviceContext &context, uint8_t frameInFlightIndex)
{
    m_lastFogInfo[frameInFlightIndex] = m_currentFogInfo;

    const auto &defaultQueueFamilyIndex =
        star::core::helper::GetEngineDefaultQueue(context.getEventBus(), context.getGraphicsManagers().queueManager,
                                                  star::Queue_Type::Tcompute)
            ->getParentQueueFamilyIndex();

    return std::make_unique<FogControlInfoTransfer>(FogShaderParameterCalculator{m_currentFogInfo},
                                                    defaultQueueFamilyIndex);
}

bool FogInfoController::doesFrameInFlightDataNeedUpdated(const star::common::FrameTracker &frameTracker) const
{
    const size_t frameInFlightIndex = static_cast<size_t>(frameTracker.getCurrent().getFrameInFlightIndex());
    return m_currentFogInfo != m_lastFogInfo[frameInFlightIndex];
}

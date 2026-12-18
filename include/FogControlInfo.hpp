#pragma once

#include "FogShaderParameterCalculator.hpp"
#include "ManagerController_RenderResource_Buffer.hpp"
#include "TransferRequest_Buffer.hpp"
#include <star_volume/struct/FogInfo.hpp>

#include <star_common/FrameTracker.hpp>

class FogControlInfoTransfer : public star::TransferRequest::Buffer
{
  public:
    FogControlInfoTransfer(FogShaderParameterCalculator calculator, uint32_t computeQueueFamilyIndex)
        : calculator(std::move(calculator)), computeQueueFamilyIndex(computeQueueFamilyIndex)
    {
    }
    ~FogControlInfoTransfer() = default;

    std::unique_ptr<star::StarBuffers::Buffer> createStagingBuffer(
        star::core::device::StarDevice &device) const override;

    std::unique_ptr<star::StarBuffers::Buffer> createFinal(
        star::core::device::StarDevice &device, const std::vector<uint32_t> &transferQueueFamilyIndex) const override;

    void writeDataToStageBuffer(star::StarBuffers::Buffer &buffer) const override;

  private:
    const FogShaderParameterCalculator calculator;
    const uint32_t computeQueueFamilyIndex;
};

class FogInfoController : public star::ManagerController::RenderResource::Buffer
{
  public:
    FogInfoController() = default;

    virtual ~FogInfoController() = default;

    FogInfoController(star::volume::FogInfo currentFogInfo) : m_currentFogInfo(std::move(currentFogInfo))
    {
    }

    void prepRender(star::core::device::DeviceContext &context, uint8_t numFramesInFlight) override;

    vk::PipelineStageFlags waitStage() const override
    {
        return vk::PipelineStageFlagBits::eComputeShader;
    }

    std::unique_ptr<star::TransferRequest::Buffer> createTransferRequest(star::core::device::DeviceContext &context,
                                                                         uint8_t frameInFlightIndex) override;
    star::volume::FogInfo &getFogInfo()
    {
        return m_currentFogInfo;
    }
    const star::volume::FogInfo &getFogInfo() const
    {
        return m_currentFogInfo;
    }
    void setFogInfo(star::volume::FogInfo fogInfo)
    {
        m_currentFogInfo = std::move(fogInfo);
    }

  protected:
    bool doesFrameInFlightDataNeedUpdated(const star::common::FrameTracker &frameTracker) const override;

  private:
    star::volume::FogInfo m_currentFogInfo;
    std::vector<star::volume::FogInfo> m_lastFogInfo;
};
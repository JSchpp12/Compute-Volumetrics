#include "FogShaderParameterCalculator.hpp"

#include <utility>

FogShaderParameterCalculator::FogShaderParameterCalculator(star::volume::FogInfo fogInfo) : m_fogInfo(std::move(fogInfo))
{
}

FinalizedInfo FogShaderParameterCalculator::operator()() const
{
    return FinalizedInfo{this->m_fogInfo.linearInfo.nearDist,
                         this->m_fogInfo.linearInfo.farDist,
                         this->m_fogInfo.expFogInfo.density,
                         this->m_fogInfo.marchedInfo.defaultDensity,
                         this->m_fogInfo.marchedInfo.getSigmaAbsorption(),
                         this->m_fogInfo.marchedInfo.getSigmaScattering(),
                         this->m_fogInfo.marchedInfo.getLightPropertyDirG(),
                         this->m_fogInfo.marchedInfo.stepSizeDist,
                         this->m_fogInfo.marchedInfo.stepSizeDist_light,
                         this->m_fogInfo.marchedInfo.getDensityMultiplier(),
                         this->m_fogInfo.marchedInfo.getColorTransparencyCutoff(),
                         this->m_fogInfo.marchedInfo.getDistanceTransparencyCutoff(),
                         this->m_fogInfo.marchedInfo.getLightExtinctionScale(),
                         this->m_fogInfo.marchedInfo.getShadowBias(),
                         25600,
                         uint32_t(0)};
}

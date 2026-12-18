#include "FogShaderParameterCalculator.hpp"

#include <star_volume/util/to_shader/ExpFogCalculator.hpp>
#include <star_volume/util/to_shader/LinearFogCalculator.hpp>
#include <star_volume/util/to_shader/MarchedFogCalculator.hpp>

#include <utility>

FogShaderParameterCalculator::FogShaderParameterCalculator(star::volume::FogInfo fogInfo) : m_fogInfo(std::move(fogInfo))
{
}

star::volume::to_shader::FinalizedInfo FogShaderParameterCalculator::operator()() const
{
    star::volume::to_shader::FinalizedInfo finalized;
    (void)star::volume::to_shader::LinearFogCalculator{&this->m_fogInfo.linearInfo}(finalized);
    (void)star::volume::to_shader::ExpFogCalculator{&this->m_fogInfo.expFogInfo}(finalized);
    (void)star::volume::to_shader::MarchedFogCalculator{&this->m_fogInfo.marchedInfo}(finalized);
    return finalized;
}

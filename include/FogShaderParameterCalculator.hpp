#pragma once

#include <star_volume/struct/FogInfo.hpp>
#include <star_volume/util/to_shader/FinalizedInfo.hpp>

/// @brief Produces the flat shader parameter block for a fog configuration.
class FogShaderParameterCalculator
{
  public:
    explicit FogShaderParameterCalculator(star::volume::FogInfo fogInfo);

    star::volume::to_shader::FinalizedInfo operator()() const;

  private:
    star::volume::FogInfo m_fogInfo;
};

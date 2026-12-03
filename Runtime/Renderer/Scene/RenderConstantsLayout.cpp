#include "Runtime/Renderer/Scene/RenderConstantsLayout.h"

#include "Runtime/Renderer/Material/MaterialTypes.h"

bool MaterialUsesPassConstantBuffers(const Material& material)
{
	for (const ShaderConstantBuffer& layout : material.constantLayout)
	{
		if (layout.Register >= RenderRegisters::MaterialConstants)
		{
			return true;
		}
	}

	return false;
}

bool IsPassBoundConstantRegister(const Material& material, uint32_t registerIndex, uint32_t space)
{
	if (space != 0 || !MaterialUsesPassConstantBuffers(material))
	{
		return false;
	}

	return registerIndex <= RenderRegisters::ObjectConstants;
}

bool IsPassBoundShaderResource(uint32_t registerIndex, uint32_t space)
{
	return space == 0
		&& (registerIndex == RenderRegisters::ShadowMap
			|| registerIndex == RenderRegisters::IrradianceMap
			|| registerIndex == RenderRegisters::BrdfLut
			|| registerIndex == RenderRegisters::PrefilterMap);
}

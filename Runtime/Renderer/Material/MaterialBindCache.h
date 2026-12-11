#pragma once

#include "Runtime/Renderer/Resource/FrameContext.h"
#include "Runtime/Renderer/Material/MaterialTypes.h"

class RHIDevice;
class RHIGraphicsCommandList;
class RHITexture;
class TextureSystemServices;

class MaterialBindCache
{
public:
	explicit MaterialBindCache(RHIDevice* device);

	[[nodiscard]] bool Bind(
		FrameContext& frameContext,
		RHIGraphicsCommandList* commandList,
		const Material& material,
		const MaterialInstance& instance,
		TextureSystemServices& textureServices,
		RHITexture* shadowMap,
		RHITexture* irradianceMap,
		RHITexture* brdfLut,
		RHITexture* prefilterMap) const;

private:
	RHIDevice* m_device = nullptr;
};

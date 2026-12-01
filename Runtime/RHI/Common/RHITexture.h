#pragma once

#include "Runtime/RHI/Common/RHIFormat.h"

enum class ERHITextureUsage
{
	RenderTarget,
	DepthStencil,
	ShaderResource,
	UnorderedAccess
};

struct RHITextureDesc
{
	uint32_t Width = 0;
	uint32_t Height = 0;
	uint32_t MipLevels = 1;
	uint32_t ArraySize = 1;
	// ArraySize is 6. The SRV is a texture cube; the resource itself is a 2D array.
	bool CubeMap = false;
	uint32_t SampleCount = 1;
	uint32_t SampleQuality = 0;
	ERHITextureUsage Usage = ERHITextureUsage::ShaderResource;
	ERHIFormat Format = ERHIFormat::R8G8B8A8_UNORM;
	// Unknown uses Format. Depth that is also sampled is R32_TYPELESS with a typed DSV and SRV.
	ERHIFormat depthStencilViewFormat = ERHIFormat::Unknown;
	ERHIFormat shaderResourceViewFormat = ERHIFormat::Unknown;

	// Optional label for GPU debug tools (PIX, RenderDoc). UTF-8.
	const char* DebugName = nullptr;
};
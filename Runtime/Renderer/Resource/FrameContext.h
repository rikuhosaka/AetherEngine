#pragma once

#include "Runtime/RHI/Common/RHIDescriptor.h"

#include <cstdint>

class RHIGraphicsCommandList;
class RHIUploadBuffer;
class RHITexture;
class RHITransientDescriptorAllocator;
class RHIBindlessTextureAllocator;

struct FrameContext
{
	uint32_t frameIndex = 0;
	uint64_t fenceValue = 0;

	RHIGraphicsCommandList* graphicsCommandList = nullptr;
	RHIUploadBuffer* uploadBuffer = nullptr;
	RHITransientDescriptorAllocator* transientDescriptors = nullptr;
	RHIBindlessTextureAllocator* bindlessTextures = nullptr;

	RtvHandle backBufferRtv{};
	RtvHandle sceneColorRtv{};
	DsvHandle depthDsv{};
	RHITexture* backBuffer = nullptr;
	RHITexture* sceneColor = nullptr;
	RHITexture* depthTexture = nullptr;

	uint32_t backBufferIndex = 0;
	uint32_t renderWidth = 0;
	uint32_t renderHeight = 0;
};

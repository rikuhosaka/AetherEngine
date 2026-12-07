#pragma once

#include "Runtime/RHI/Common/RHIDescriptor.h"

#include <cstdint>

class RHITexture;
class RHITransientDescriptorAllocator;

class RHIBindlessTextureAllocator
{
public:
	virtual ~RHIBindlessTextureAllocator() = default;

	// Descriptor 0 is the null Texture2D. A failed allocation returns UINT32_MAX.
	virtual uint32_t Allocate(RHITexture* texture) = 0;
	virtual void Release(uint32_t index) = 0;

	// Recycles released indices after the in-flight frames have finished, and resets that frame's transient slice.
	virtual void BeginFrame(uint32_t frameIndex) = 0;

	virtual RHITransientDescriptorAllocator* GetTransientAllocator(uint32_t frameIndex) = 0;
	virtual GpuDescHandle GetTableGpuHandle() const = 0;
};

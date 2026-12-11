#pragma once

#include "Runtime/RHI/Common/RHIResource.h"

class RHIResource;
class RHIBuffer;
class RHITexture;
class RHIUploadBuffer;

class RHICommandList
{
public:
	virtual ~RHICommandList() = default;

	virtual void Reset() = 0;
	virtual void Close() = 0;
	[[nodiscard]] virtual bool IsRecording() const = 0;

	virtual void CopyBufferRegion(
		RHIBuffer* dstBuffer,
		size_t dstOffset,
		RHIUploadBuffer* srcUpload,
		size_t srcOffset,
		size_t numBytes) = 0;
	// Copies one mip of one array slice from a placed upload footprint into dstTexture.
	// dstSubresource: D3D12 subresource index (mip + arraySlice * mipCount).
	// bytesPerRow: source row pitch in bytes (may include padding).
	// numRows: mip height in texels; when zero, derived from dstSubresource.
	virtual void CopyTextureRegion(
		RHITexture* dstTexture,
		uint32_t dstSubresource,
		RHIUploadBuffer* srcUpload,
		size_t srcOffset,
		uint32_t bytesPerRow,
		uint32_t numRows) = 0;

	virtual void ResourceBarrier(RHIResource* resource, ERHIResourceState stateAfter) = 0;

	// GPU debug markers (PIX / RenderDoc). No-op when disabled.
	virtual void BeginDebugEvent(const char* name) = 0;
	virtual void EndDebugEvent() = 0;

protected:
	RHICommandList() = default;
};

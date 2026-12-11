#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/DX12/Command/DX12CommandList.h"
#include "Runtime/RHI/Interface/RHICopyCommandList.h"

#include <memory>

class DX12Device;

class DX12CopyCommandList final : public RHICopyCommandList, public DX12CommandList
{
public:
	~DX12CopyCommandList() override = default;

	void Reset() override;
	void Close() override;
	[[nodiscard]] bool IsRecording() const override;

	void CopyBufferRegion(
		RHIBuffer* dstBuffer,
		size_t dstOffset,
		RHIUploadBuffer* srcUpload,
		size_t srcOffset,
		size_t numBytes) override;
	void CopyTextureRegion(
		RHITexture* dstTexture,
		uint32_t dstSubresource,
		RHIUploadBuffer* srcUpload,
		size_t srcOffset,
		uint32_t bytesPerRow,
		uint32_t numRows) override;
	void ResourceBarrier(RHIResource* resource, ERHIResourceState stateAfter) override;

	void BeginDebugEvent(const char* name) override;
	void EndDebugEvent() override;

private:
	explicit DX12CopyCommandList(const DX12Device* dxDevice);

	static Result<std::unique_ptr<DX12CopyCommandList>> Create(const DX12Device* dxDevice);

	friend class DX12Device;
};

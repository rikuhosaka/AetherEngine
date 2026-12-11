#include "DX12CopyCommandList.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/RHI/DX12/Common/DX12Result.h"
#include "Runtime/RHI/Interface/RHIResource.h"

Result<std::unique_ptr<DX12CopyCommandList>> DX12CopyCommandList::Create(const DX12Device* dxDevice)
{
	return MakeResourceResult(
		std::unique_ptr<DX12CopyCommandList>(new DX12CopyCommandList(dxDevice)),
		"Failed to create copy command list");
}

DX12CopyCommandList::DX12CopyCommandList(const DX12Device* dxDevice)
	: RHICopyCommandList()
	, DX12CommandList(dxDevice, Type::Copy)
{
}

void DX12CopyCommandList::Reset()
{
	(void)DX12CommandList::Reset();
}

void DX12CopyCommandList::Close()
{
	DX12CommandList::Close();
}

bool DX12CopyCommandList::IsRecording() const
{
	return DX12CommandList::IsRecording();
}

void DX12CopyCommandList::CopyBufferRegion(
	RHIBuffer* dstBuffer,
	size_t dstOffset,
	RHIUploadBuffer* srcUpload,
	size_t srcOffset,
	size_t numBytes)
{
	DX12CommandList::CopyBufferRegion(dstBuffer, dstOffset, srcUpload, srcOffset, numBytes);
}

void DX12CopyCommandList::CopyTextureRegion(
	RHITexture* dstTexture,
	uint32_t dstSubresource,
	RHIUploadBuffer* srcUpload,
	size_t srcOffset,
	uint32_t bytesPerRow,
	uint32_t numRows)
{
	DX12CommandList::CopyTextureRegion(
		dstTexture,
		dstSubresource,
		srcUpload,
		srcOffset,
		bytesPerRow,
		numRows);
}

void DX12CopyCommandList::ResourceBarrier(RHIResource* resource, ERHIResourceState newState)
{
	if (resource == nullptr)
	{
		LOG_FATAL(LogCategory::RHI, "ResourceBarrier called with null resource");
		return;
	}
	resource->TransitionResource(newState, this);
}

void DX12CopyCommandList::BeginDebugEvent(const char* name)
{
	DX12CommandList::BeginDebugEvent(name);
}

void DX12CopyCommandList::EndDebugEvent()
{
	DX12CommandList::EndDebugEvent();
}

#pragma once

#include "Runtime/RHI/Interface/RHICommandList.h"

#include <memory>

class DX12Device;
class CommandListImpl;

// Native command allocator and list shared by graphics and copy lists.
// This type is not an RHI command list; the RHI overrides live on the derived list.
class DX12CommandList
{
public:
	virtual ~DX12CommandList();

	[[nodiscard]] bool Reset();
	void Close();
	[[nodiscard]] bool IsRecording() const;

	void CopyBufferRegion(
		RHIBuffer* dstBuffer,
		size_t dstOffset,
		RHIUploadBuffer* srcUpload,
		size_t srcOffset,
		size_t numBytes);
	void CopyTextureRegion(
		RHITexture* dstTexture,
		uint32_t dstSubresource,
		RHIUploadBuffer* srcUpload,
		size_t srcOffset,
		uint32_t bytesPerRow,
		uint32_t numRows);

	void BeginDebugEvent(const char* name);
	void EndDebugEvent();

	[[nodiscard]] bool IsValid() const;
	[[nodiscard]] CommandListImpl* GetImpl() const;

	[[nodiscard]] static DX12CommandList* From(RHICommandList* commandList);
	[[nodiscard]] static const DX12CommandList* From(const RHICommandList* commandList);

protected:
	enum class Type
	{
		Direct,
		Copy,
	};

	DX12CommandList(const DX12Device* dxDevice, Type type);

private:
	std::unique_ptr<CommandListImpl> m_impl = nullptr;
	bool m_isRecording = false;
};

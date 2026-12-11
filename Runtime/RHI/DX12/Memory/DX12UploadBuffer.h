#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Interface/RHIUploadBuffer.h"

#include <memory>

class ResourceImpl;
class DX12Device;

class DX12UploadBuffer final : public RHIUploadBuffer
{
public:
	~DX12UploadBuffer() override;

	void Reset() override;
	RHIUploadAllocation Allocate(size_t size, size_t alignment) override;

	void TransitionResource(ERHIResourceState newState, const RHICommandList* commandList) override;

	[[nodiscard]] bool IsValid() const;
	[[nodiscard]] void* GetMappedBase() const { return m_mappedBase; }
	[[nodiscard]] uint64_t GetGpuVirtualAddress() const { return m_gpuVirtualAddress; }
	[[nodiscard]] size_t GetCapacity() const { return m_capacity; }

private:
	explicit DX12UploadBuffer(size_t capacityInBytes, const DX12Device* dxDevice);

	static Result<std::unique_ptr<DX12UploadBuffer>> Create(size_t capacityInBytes, const DX12Device* dxDevice);

	std::unique_ptr<ResourceImpl> m_impl;
	const DX12Device* m_device = nullptr;

	ResourceImpl* GetImpl() const { return m_impl.get(); }

	friend class DX12CommandList;

	void* m_mappedBase = nullptr;
	uint64_t m_gpuVirtualAddress = 0;
	size_t m_capacity = 0;
	size_t m_cursor = 0;

	friend class DX12Device;
};

#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Interface/RHITransientDescriptorAllocator.h"

#include <memory>

struct ID3D12DescriptorHeap;

class DX12Device;
class HeapImpl;

class DX12TransientDescriptorAllocator final : public RHITransientDescriptorAllocator
{
public:
	~DX12TransientDescriptorAllocator() override;

	void Reset() override;
	uint32_t Allocate() override;
	CpuDescHandle GetCpuHandle(uint32_t descriptorIndex) const override;
	GpuDescHandle GetGpuHandle(uint32_t descriptorIndex) const override;

	[[nodiscard]] bool IsValid() const;

	// Cursor over an existing shader-visible heap. The heap is kept alive by this view as well.
	static std::unique_ptr<DX12TransientDescriptorAllocator> CreateView(
		ID3D12DescriptorHeap* heap,
		uint32_t descriptorSize,
		uint64_t cpuStart,
		uint64_t gpuStart,
		uint32_t count);

private:
	DX12TransientDescriptorAllocator(uint32_t numDescriptors, const DX12Device* dxDevice);
	DX12TransientDescriptorAllocator(
		ID3D12DescriptorHeap* heap,
		uint32_t descriptorSize,
		uint64_t cpuStart,
		uint64_t gpuStart,
		uint32_t count);

	static Result<std::unique_ptr<DX12TransientDescriptorAllocator>> Create(
		uint32_t numDescriptors,
		const DX12Device* dxDevice);

	std::unique_ptr<HeapImpl> m_impl;
	uint32_t m_descriptorSize = 0;
	uint32_t m_totalCount = 0;
	uint32_t m_currentOffset = 0;
	uint64_t m_cpuStart = 0;
	uint64_t m_gpuStart = 0;

	HeapImpl* GetImpl() const { return m_impl.get(); }

	friend class DX12Device;
	friend class DX12CommandList;
	friend class DX12GraphicsCommandList;
};

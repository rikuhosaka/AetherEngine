#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Interface/RHIBindlessTextureAllocator.h"

#include <memory>
#include <vector>

class DX12Device;
class DX12TransientDescriptorAllocator;
class HeapImpl;

class DX12BindlessTextureAllocator final : public RHIBindlessTextureAllocator
{
public:
	~DX12BindlessTextureAllocator() override;

	uint32_t Allocate(RHITexture* texture) override;
	void Release(uint32_t index) override;
	void BeginFrame(uint32_t frameIndex) override;
	RHITransientDescriptorAllocator* GetTransientAllocator(uint32_t frameIndex) override;
	GpuDescHandle GetTableGpuHandle() const override;

	[[nodiscard]] bool IsValid() const;

private:
	DX12BindlessTextureAllocator(
		DX12Device* device,
		uint32_t persistentCount,
		uint32_t transientCountPerFrame,
		uint32_t frameCount);

	static Result<std::unique_ptr<DX12BindlessTextureAllocator>> Create(
		DX12Device* device,
		uint32_t persistentCount,
		uint32_t transientCountPerFrame,
		uint32_t frameCount);

	struct PendingRelease
	{
		uint32_t index = 0;
		uint32_t framesRemaining = 0;
	};

	DX12Device* m_device = nullptr;
	std::unique_ptr<HeapImpl> m_impl{};
	uint32_t m_descriptorSize = 0;
	uint32_t m_persistentCount = 0;
	uint32_t m_nextIndex = 1;
	uint64_t m_cpuStart = 0;
	uint64_t m_gpuStart = 0;
	GpuDescHandle m_tableGpuHandle{};
	std::vector<uint32_t> m_freeIndices{};
	std::vector<PendingRelease> m_pendingReleases{};
	std::vector<std::unique_ptr<DX12TransientDescriptorAllocator>> m_transientAllocators{};

	[[nodiscard]] CpuDescHandle CpuHandleForIndex(uint32_t index) const;

	friend class DX12Device;
};

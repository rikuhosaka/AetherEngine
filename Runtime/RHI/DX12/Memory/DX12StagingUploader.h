#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Interface/RHIStagingUploader.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

class DX12Device;
class DX12UploadBuffer;

class DX12StagingUploader final : public RHIStagingUploader
{
public:
	~DX12StagingUploader() override = default;

	void Reclaim(RHIFence* fence) override;
	RHIStagingAllocation Allocate(size_t size, size_t alignment, RHIFence* fence) override;
	void CloseBatch(uint64_t fenceValue) override;

	[[nodiscard]] bool IsValid() const;

private:
	struct Range
	{
		size_t begin = 0;
		size_t end = 0;
		uint64_t fenceValue = 0;
	};

	struct OneShot
	{
		std::unique_ptr<RHIUploadBuffer> buffer{};
		uint64_t fenceValue = 0;
		bool submitted = false;
	};

	DX12StagingUploader(DX12Device* device, size_t capacityInBytes);

	static Result<std::unique_ptr<DX12StagingUploader>> Create(DX12Device* device, size_t capacityInBytes);

	[[nodiscard]] bool Intersects(size_t begin, size_t end) const;
	[[nodiscard]] bool TryFindOffset(size_t size, size_t alignment, size_t& outOffset) const;
	[[nodiscard]] RHIStagingAllocation CommitRing(size_t offset, size_t size);
	[[nodiscard]] RHIStagingAllocation AllocateOneShot(size_t size, size_t alignment);

	DX12Device* m_device = nullptr;
	std::unique_ptr<DX12UploadBuffer> m_ring{};
	size_t m_capacity = 0;
	size_t m_cursor = 0;
	std::vector<Range> m_open{};
	std::deque<Range> m_inFlight{};
	std::vector<OneShot> m_oneShots{};

	friend class DX12Device;
};

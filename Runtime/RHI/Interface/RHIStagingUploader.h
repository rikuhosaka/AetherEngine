#pragma once

#include "Runtime/RHI/Interface/RHIUploadBuffer.h"

#include <cstddef>
#include <cstdint>

class RHIFence;
class RHIUploadBuffer;

struct RHIStagingAllocation
{
	RHIUploadBuffer* upload = nullptr;
	void* cpuAddress = nullptr;
	uint64_t gpuVirtualAddress = 0;
	size_t offset = 0;
	size_t size = 0;
};

// Upload ring for asset copies. Retired by the fence passed to CloseBatch, not by the frame slot.
class RHIStagingUploader
{
public:
	virtual ~RHIStagingUploader() = default;

	// Drops submitted ranges whose fence has completed.
	virtual void Reclaim(RHIFence* fence) = 0;

	// Allocates bytes from the ring. Blocks on the oldest submitted range when the ring is full
	// and fence can wait. A request larger than the ring, or one that does not fit among
	// ranges that have not been submitted, uses a one-shot upload buffer.
	virtual RHIStagingAllocation Allocate(size_t size, size_t alignment, RHIFence* fence) = 0;

	// Makes every allocation since the previous close stay live until fenceValue completes.
	virtual void CloseBatch(uint64_t fenceValue) = 0;

protected:
	RHIStagingUploader() = default;
};

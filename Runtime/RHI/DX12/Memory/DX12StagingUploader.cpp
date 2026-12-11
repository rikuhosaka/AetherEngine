#include "Runtime/RHI/DX12/Memory/DX12StagingUploader.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/RHI/DX12/Common/DX12Result.h"
#include "Runtime/RHI/DX12/Device/DX12Device.h"
#include "Runtime/RHI/DX12/Memory/DX12UploadBuffer.h"
#include "Runtime/RHI/Interface/RHIFence.h"

#include <cstddef>

namespace
{
size_t AlignUp(size_t value, size_t alignment)
{
	if (alignment < 1)
	{
		alignment = 1;
	}
	const size_t remainder = value % alignment;
	return remainder == 0 ? value : value + (alignment - remainder);
}
}

Result<std::unique_ptr<DX12StagingUploader>> DX12StagingUploader::Create(
	DX12Device* device,
	size_t capacityInBytes)
{
	return MakeResourceResult(
		std::unique_ptr<DX12StagingUploader>(new DX12StagingUploader(device, capacityInBytes)),
		"Failed to create staging uploader");
}

DX12StagingUploader::DX12StagingUploader(DX12Device* device, size_t capacityInBytes)
	: m_device(device)
	, m_capacity(capacityInBytes)
{
	if (m_device == nullptr || m_capacity == 0)
	{
		LOG_FATAL(LogCategory::RHI, "Staging uploader requires a device and non-zero capacity");
		return;
	}

	auto ringResult = m_device->CreateUploadBuffer(m_capacity);
	if (!ringResult)
	{
		return;
	}

	m_ring.reset(static_cast<DX12UploadBuffer*>(ringResult.value.release()));
}

bool DX12StagingUploader::IsValid() const
{
	return m_ring != nullptr && m_ring->IsValid() && m_capacity > 0;
}

bool DX12StagingUploader::Intersects(size_t begin, size_t end) const
{
	const auto overlaps = [begin, end](size_t rangeBegin, size_t rangeEnd)
	{
		return begin < rangeEnd && rangeBegin < end;
	};

	for (const Range& range : m_open)
	{
		if (overlaps(range.begin, range.end))
		{
			return true;
		}
	}
	for (const Range& range : m_inFlight)
	{
		if (overlaps(range.begin, range.end))
		{
			return true;
		}
	}
	return false;
}

bool DX12StagingUploader::TryFindOffset(size_t size, size_t alignment, size_t& outOffset) const
{
	const auto fits = [this, size](size_t offset)
	{
		return offset <= m_capacity
			&& size <= m_capacity - offset
			&& !Intersects(offset, offset + size);
	};

	const size_t aligned = AlignUp(m_cursor, alignment);
	if (fits(aligned))
	{
		outOffset = aligned;
		return true;
	}

	const size_t wrapped = AlignUp(0, alignment);
	if (wrapped != aligned && fits(wrapped))
	{
		outOffset = wrapped;
		return true;
	}

	return false;
}

RHIStagingAllocation DX12StagingUploader::CommitRing(size_t offset, size_t size)
{
	Range range{};
	range.begin = offset;
	range.end = offset + size;
	m_open.push_back(range);
	m_cursor = range.end;

	RHIStagingAllocation allocation{};
	allocation.upload = m_ring.get();
	allocation.cpuAddress = static_cast<std::byte*>(m_ring->GetMappedBase()) + offset;
	allocation.gpuVirtualAddress = m_ring->GetGpuVirtualAddress() + offset;
	allocation.offset = offset;
	allocation.size = size;
	return allocation;
}

RHIStagingAllocation DX12StagingUploader::AllocateOneShot(size_t size, size_t alignment)
{
	auto bufferResult = m_device->CreateUploadBuffer(size);
	if (!bufferResult)
	{
		LOG_ERROR(LogCategory::RHI, "Staging one-shot upload buffer creation failed");
		return {};
	}

	RHIUploadBuffer* upload = bufferResult.value.get();
	const RHIUploadAllocation placed = upload->Allocate(size, alignment);
	if (placed.cpuAddress == nullptr)
	{
		LOG_ERROR(LogCategory::RHI, "Staging one-shot allocation failed");
		return {};
	}

	OneShot oneShot{};
	oneShot.buffer = std::move(bufferResult.value);
	m_oneShots.push_back(std::move(oneShot));

	RHIStagingAllocation allocation{};
	allocation.upload = upload;
	allocation.cpuAddress = placed.cpuAddress;
	allocation.gpuVirtualAddress = placed.gpuVirtualAddress;
	allocation.offset = placed.offset;
	allocation.size = placed.size;
	return allocation;
}

void DX12StagingUploader::Reclaim(RHIFence* fence)
{
	if (fence == nullptr)
	{
		return;
	}

	while (!m_inFlight.empty() && fence->IsComplete(m_inFlight.front().fenceValue))
	{
		m_inFlight.pop_front();
	}

	std::erase_if(m_oneShots, [fence](const OneShot& oneShot)
	{
		return oneShot.submitted && fence->IsComplete(oneShot.fenceValue);
	});
}

RHIStagingAllocation DX12StagingUploader::Allocate(size_t size, size_t alignment, RHIFence* fence)
{
	if (!IsValid() || size == 0)
	{
		return {};
	}

	if (alignment < 1)
	{
		alignment = 1;
	}

	if (size > m_capacity)
	{
		return AllocateOneShot(size, alignment);
	}

	for (;;)
	{
		Reclaim(fence);

		size_t offset = 0;
		if (TryFindOffset(size, alignment, offset))
		{
			return CommitRing(offset, size);
		}

		if (m_inFlight.empty() || fence == nullptr)
		{
			return AllocateOneShot(size, alignment);
		}

		const uint64_t oldestFence = m_inFlight.front().fenceValue;
		fence->WaitCPU(oldestFence);
		if (!fence->IsComplete(oldestFence))
		{
			LOG_ERROR(LogCategory::RHI, "Staging ring wait finished before the copy fence completed");
			return {};
		}
	}
}

void DX12StagingUploader::CloseBatch(uint64_t fenceValue)
{
	if (fenceValue == 0)
	{
		LOG_ERROR(LogCategory::RHI, "Staging batch requires a non-zero fence value");
		return;
	}

	for (Range& range : m_open)
	{
		range.fenceValue = fenceValue;
		m_inFlight.push_back(range);
	}
	m_open.clear();

	for (OneShot& oneShot : m_oneShots)
	{
		if (!oneShot.submitted)
		{
			oneShot.fenceValue = fenceValue;
			oneShot.submitted = true;
		}
	}
}

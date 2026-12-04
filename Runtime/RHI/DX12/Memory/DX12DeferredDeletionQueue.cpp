#include "DX12DeferredDeletionQueue.h"

#include "Runtime/RHI/DX12/Sync/DX12Fence.h"

void DX12DeferredDeletionQueue::Enqueue(uint64_t fenceValue, Microsoft::WRL::ComPtr<ID3D12Resource> resource)
{
	if (resource == nullptr)
	{
		return;
	}

	Entry entry;
	entry.fenceValue = fenceValue;
	entry.resource = std::move(resource);
	m_entries.push_back(std::move(entry));
}

void DX12DeferredDeletionQueue::Flush(DX12Fence* fence)
{
	if (fence == nullptr)
	{
		return;
	}

	std::erase_if(m_entries, [fence](Entry& entry)
	{
		if (!fence->IsComplete(entry.fenceValue))
		{
			return false;
		}

		entry.resource.Reset();
		return true;
	});
}

void DX12DeferredDeletionQueue::Drain()
{
	for (Entry& entry : m_entries)
	{
		entry.resource.Reset();
	}
	m_entries.clear();
}

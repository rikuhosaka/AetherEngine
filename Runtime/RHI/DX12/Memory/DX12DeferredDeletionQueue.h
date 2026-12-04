#pragma once

#include <d3d12.h>

#include <cstdint>
#include <vector>

#include <wrl/client.h>

class DX12Fence;

class DX12DeferredDeletionQueue
{
public:
	void Enqueue(uint64_t fenceValue, Microsoft::WRL::ComPtr<ID3D12Resource> resource);
	void Flush(DX12Fence* fence);
	void Drain();

private:
	struct Entry
	{
		uint64_t fenceValue = 0;
		Microsoft::WRL::ComPtr<ID3D12Resource> resource;
	};

	std::vector<Entry> m_entries;
};

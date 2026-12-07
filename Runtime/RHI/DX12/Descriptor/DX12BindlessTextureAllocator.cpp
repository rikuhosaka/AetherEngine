#include "Runtime/RHI/DX12/Descriptor/DX12BindlessTextureAllocator.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/RHI/DX12/Common/DX12Result.h"
#include "Runtime/RHI/DX12/Debug/DX12GpuNaming.h"
#include "Runtime/RHI/DX12/Descriptor/AllocatorImpl.h"
#include "Runtime/RHI/DX12/Descriptor/DX12TransientDescriptorAllocator.h"
#include "Runtime/RHI/DX12/Device/DX12Device.h"
#include "Runtime/RHI/DX12/Device/DeviceImpl.h"
#include "Runtime/RHI/Interface/RHITexture.h"

#include <algorithm>
#include <format>

namespace
{
	constexpr uint32_t kInvalidDescriptorIndex = 0xffffffffu;
}

bool DX12BindlessTextureAllocator::IsValid() const
{
	return m_impl != nullptr && m_impl->heap != nullptr && m_persistentCount > 1 && m_tableGpuHandle.ptr != 0;
}

Result<std::unique_ptr<DX12BindlessTextureAllocator>> DX12BindlessTextureAllocator::Create(
	DX12Device* device,
	uint32_t persistentCount,
	uint32_t transientCountPerFrame,
	uint32_t frameCount)
{
	return MakeResourceResult(
		std::unique_ptr<DX12BindlessTextureAllocator>(
			new DX12BindlessTextureAllocator(device, persistentCount, transientCountPerFrame, frameCount)),
		"Failed to create bindless texture allocator");
}

DX12BindlessTextureAllocator::DX12BindlessTextureAllocator(
	DX12Device* device,
	uint32_t persistentCount,
	uint32_t transientCountPerFrame,
	uint32_t frameCount)
	: m_device(device)
	, m_impl(std::make_unique<HeapImpl>())
	, m_persistentCount(persistentCount)
{
	if (device == nullptr || persistentCount <= 1 || transientCountPerFrame == 0 || frameCount == 0)
	{
		LOG_FATAL(LogCategory::RHI, "Bindless texture allocator requires a device and non-zero heap regions");
		m_persistentCount = 0;
		return;
	}

	const uint64_t descriptorCount =
		static_cast<uint64_t>(persistentCount)
		+ static_cast<uint64_t>(transientCountPerFrame) * static_cast<uint64_t>(frameCount);
	if (descriptorCount > 0xffffffffu)
	{
		LOG_FATAL(LogCategory::RHI, "Bindless texture allocator descriptor count overflows");
		m_persistentCount = 0;
		return;
	}

	ID3D12Device* d3dDevice = device->GetImpl()->device.Get();
	D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
	heapDesc.NumDescriptors = static_cast<UINT>(descriptorCount);
	heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;

	const HRESULT hr = d3dDevice->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_impl->heap));
	if (FAILED(hr))
	{
		m_persistentCount = 0;
		return;
	}

	m_descriptorSize = d3dDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	m_cpuStart = m_impl->heap->GetCPUDescriptorHandleForHeapStart().ptr;
	m_gpuStart = m_impl->heap->GetGPUDescriptorHandleForHeapStart().ptr;
	m_tableGpuHandle.ptr = m_gpuStart;

	DX12GpuNaming::SetName(
		m_impl->heap.Get(),
		std::format("Heap/CBV_SRV_UAV/Bindless/{}", descriptorCount));

	device->WriteNullShaderResourceView(CpuHandleForIndex(0));

	m_transientAllocators.reserve(frameCount);
	for (uint32_t frameIndex = 0; frameIndex < frameCount; ++frameIndex)
	{
		const uint32_t baseDescriptor = persistentCount + frameIndex * transientCountPerFrame;
		const uint64_t byteOffset = static_cast<uint64_t>(baseDescriptor) * static_cast<uint64_t>(m_descriptorSize);
		auto view = DX12TransientDescriptorAllocator::CreateView(
			m_impl->heap.Get(),
			m_descriptorSize,
			m_cpuStart + byteOffset,
			m_gpuStart + byteOffset,
			transientCountPerFrame);
		if (view == nullptr || !view->IsValid())
		{
			LOG_FATAL(LogCategory::RHI, "Failed to create a bindless transient descriptor slice");
			m_persistentCount = 0;
			m_transientAllocators.clear();
			return;
		}
		m_transientAllocators.push_back(std::move(view));
	}
}

DX12BindlessTextureAllocator::~DX12BindlessTextureAllocator() = default;

CpuDescHandle DX12BindlessTextureAllocator::CpuHandleForIndex(uint32_t index) const
{
	return { m_cpuStart + static_cast<uint64_t>(index) * static_cast<uint64_t>(m_descriptorSize) };
}

uint32_t DX12BindlessTextureAllocator::Allocate(RHITexture* texture)
{
	if (!IsValid() || texture == nullptr)
	{
		LOG_ERROR(LogCategory::RHI, "Bindless texture allocation requires a valid heap and texture");
		return kInvalidDescriptorIndex;
	}

	uint32_t index = kInvalidDescriptorIndex;
	if (!m_freeIndices.empty())
	{
		index = m_freeIndices.back();
		m_freeIndices.pop_back();
	}
	else if (m_nextIndex < m_persistentCount)
	{
		index = m_nextIndex++;
	}

	if (index == kInvalidDescriptorIndex || index == 0)
	{
		LOG_ERROR(LogCategory::RHI, "Bindless texture descriptor heap is full");
		return kInvalidDescriptorIndex;
	}

	m_device->WriteShaderResourceView(texture, CpuHandleForIndex(index));
	return index;
}

void DX12BindlessTextureAllocator::Release(uint32_t index)
{
	if (!IsValid() || index == 0 || index >= m_persistentCount)
	{
		return;
	}

	const uint32_t delay = static_cast<uint32_t>(m_transientAllocators.size());
	m_pendingReleases.push_back(PendingRelease{ index, delay == 0 ? 1u : delay });
}

void DX12BindlessTextureAllocator::BeginFrame(uint32_t frameIndex)
{
	if (frameIndex < m_transientAllocators.size() && m_transientAllocators[frameIndex] != nullptr)
	{
		m_transientAllocators[frameIndex]->Reset();
	}

	for (PendingRelease& pending : m_pendingReleases)
	{
		if (pending.framesRemaining > 0)
		{
			--pending.framesRemaining;
		}
	}

	for (const PendingRelease& pending : m_pendingReleases)
	{
		if (pending.framesRemaining == 0)
		{
			m_freeIndices.push_back(pending.index);
		}
	}

	m_pendingReleases.erase(
		std::remove_if(
			m_pendingReleases.begin(),
			m_pendingReleases.end(),
			[](const PendingRelease& pending) { return pending.framesRemaining == 0; }),
		m_pendingReleases.end());
}

RHITransientDescriptorAllocator* DX12BindlessTextureAllocator::GetTransientAllocator(uint32_t frameIndex)
{
	if (frameIndex >= m_transientAllocators.size())
	{
		return nullptr;
	}
	return m_transientAllocators[frameIndex].get();
}

GpuDescHandle DX12BindlessTextureAllocator::GetTableGpuHandle() const
{
	return m_tableGpuHandle;
}

#include "DX12CommandList.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/RHI/DX12/Common/DX12Result.h"
#include "Runtime/RHI/DX12/Command/CommandImpl.h"
#include "Runtime/RHI/DX12/Device/DX12Device.h"
#include "Runtime/RHI/DX12/Device/DeviceImpl.h"
#include "Runtime/RHI/DX12/Memory/DX12Buffer.h"
#include "Runtime/RHI/DX12/Pipeline/DX12PipelineState.h"
#include "Runtime/RHI/DX12/Pipeline/DX12RootSignature.h"
#include "Runtime/RHI/DX12/Pipeline/PipelineImpl.h"
#include "Runtime/RHI/DX12/Descriptor/DX12DescriptorAllocator.h"
#include "Runtime/RHI/DX12/Descriptor/DX12TransientDescriptorAllocator.h"
#include "Runtime/RHI/DX12/Descriptor/DX12DSVAllocator.h"
#include "Runtime/RHI/DX12/Descriptor/DX12RTVAllocator.h"
#include "Runtime/RHI/DX12/Descriptor/AllocatorImpl.h"
#include "Runtime/RHI/DX12/Memory/DX12UploadBuffer.h"
#include "Runtime/RHI/DX12/Resource/DX12Texture.h"
#include "Runtime/RHI/DX12/Common/DX12Format.h"
#include "Runtime/RHI/DX12/Resource/ResourceImpl.h"
#include "Runtime/RHI/Interface/RHIBuffer.h"
#include "Runtime/RHI/DX12/Debug/DX12GpuNaming.h"
#include "Runtime/RHI/DX12/Debug/DX12GpuMarkers.h"

#include <atomic>
#include <format>

namespace
{
[[nodiscard]] uint32_t GetMipSlice(uint32_t subresource, uint32_t mipLevels)
{
	return mipLevels > 0 ? subresource % mipLevels : 0;
}

[[nodiscard]] uint32_t GetMipDimension(uint32_t dimension, uint32_t mipSlice)
{
	const uint32_t shifted = dimension >> mipSlice;
	return shifted > 0 ? shifted : 1u;
}
}

CommandListImpl*
DX12CommandList::GetImpl() const
{
	return m_impl.get();
}

bool DX12CommandList::IsValid() const
{
	return m_impl != nullptr && m_impl->commandAllocator != nullptr && m_impl->commandList != nullptr;
}

Result<std::unique_ptr<DX12CommandList>> DX12CommandList::Create(const DX12Device* dxDevice)
{
	return MakeResourceResult(
		std::unique_ptr<DX12CommandList>(new DX12CommandList(dxDevice)),
		"Failed to create command list");
}

DX12CommandList::DX12CommandList(const DX12Device* dxDevice)
	: m_impl(std::make_unique<CommandListImpl>())
{
	ID3D12Device* device = dxDevice->GetImpl()->device.Get();
	m_rtvDescriptorSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
	ComPtr<ID3D12CommandAllocator> commandAllocator;
	const HRESULT allocatorHr =
		device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&commandAllocator));
	if (FAILED(allocatorHr))
	{
		return;
	}
	if (FAILED(commandAllocator->Reset()))
	{
		return;
	}
	m_impl->commandAllocator = commandAllocator;
	ComPtr<ID3D12GraphicsCommandList> commandList;
	const HRESULT listHr = device->CreateCommandList(
		0,
		D3D12_COMMAND_LIST_TYPE_DIRECT,
		commandAllocator.Get(),
		nullptr,
		IID_PPV_ARGS(&commandList));
	if (FAILED(listHr))
	{
		m_impl->commandAllocator.Reset();
		return;
	}
	if (FAILED(commandList->Close()))
	{
		m_impl->commandAllocator.Reset();
		return;
	}
	m_impl->commandList = commandList;

	static std::atomic<uint32_t> s_instanceCounter = 0;
	const uint32_t instanceId = s_instanceCounter.fetch_add(1, std::memory_order_relaxed);
	const std::string allocatorName = std::format("CmdAllocator/Direct/{}", instanceId);
	const std::string commandListName = std::format("CmdList/Direct/{}", instanceId);
	DX12GpuNaming::SetName(commandAllocator.Get(), allocatorName);
	DX12GpuNaming::SetName(commandList.Get(), commandListName);
}


DX12CommandList::~DX12CommandList()
{
	if (m_isRecording)
	{
		Close();
	}

	// ComPtr owns the COM object lifetime; avoid manual Release() (double-release).
	if (m_impl != nullptr)
	{
		m_impl->commandList.Reset();
		m_impl->commandAllocator.Reset();
	}
}

bool DX12CommandList::IsRecording() const
{
	return m_isRecording;
}

void DX12CommandList::Reset()
{
	if (m_isRecording)
	{
		LOG_ERROR(LogCategory::RHI, "Command list reset requires a closed command list");
		return;
	}
	if (m_impl == nullptr || m_impl->commandAllocator == nullptr || m_impl->commandList == nullptr)
	{
		return;
	}

	const HRESULT allocatorHr = m_impl->commandAllocator->Reset();
	if (FAILED(allocatorHr))
	{
		LOG_ERROR_F(LogCategory::RHI, "Command allocator reset failed: {:#x}", static_cast<uint32_t>(allocatorHr));
		return;
	}

	const HRESULT listHr = m_impl->commandList->Reset(m_impl->commandAllocator.Get(), nullptr);
	if (FAILED(listHr))
	{
		LOG_ERROR_F(LogCategory::RHI, "Command list reset failed: {:#x}", static_cast<uint32_t>(listHr));
		return;
	}

	m_isRecording = true;
	InvalidateCachedState();
}

void DX12CommandList::Close()
{
	if (!m_isRecording || m_impl == nullptr || m_impl->commandList == nullptr)
	{
		return;
	}

	const HRESULT closeHr = m_impl->commandList->Close();
	if (FAILED(closeHr))
	{
		LOG_ERROR_F(LogCategory::RHI, "Command list close failed: {:#x}", static_cast<uint32_t>(closeHr));
		return;
	}

	m_isRecording = false;
}

void DX12CommandList::InvalidateCachedState()
{
	m_pipelineState = nullptr;
	m_graphicsRootSignature = nullptr;
	m_computeRootSignature = nullptr;
	m_descriptorHeaps.fill(nullptr);
	m_descriptorHeapCount = 0;
	m_vertexBuffers.fill({});
	m_vertexBufferBound.fill(false);
	m_indexBuffer = {};
	m_indexBufferBound = false;
}

void DX12CommandList::BindNativeDescriptorHeaps(std::span<ID3D12DescriptorHeap*> heaps)
{
	if (m_impl->commandList == nullptr || heaps.empty())
	{
		return;
	}

	const bool cacheable = heaps.size() <= m_descriptorHeaps.size();
	if (cacheable && heaps.size() == m_descriptorHeapCount)
	{
		bool matches = true;
		for (size_t heapIndex = 0; heapIndex < heaps.size(); ++heapIndex)
		{
			if (heaps[heapIndex] != m_descriptorHeaps[heapIndex])
			{
				matches = false;
				break;
			}
		}
		if (matches)
		{
			return;
		}
	}

	m_impl->commandList->SetDescriptorHeaps(static_cast<UINT>(heaps.size()), heaps.data());
	if (!cacheable)
	{
		m_descriptorHeaps.fill(nullptr);
		m_descriptorHeapCount = 0;
		return;
	}

	for (size_t heapIndex = 0; heapIndex < heaps.size(); ++heapIndex)
	{
		m_descriptorHeaps[heapIndex] = heaps[heapIndex];
	}
	m_descriptorHeapCount = static_cast<uint32_t>(heaps.size());
}

void
DX12CommandList::SetPipelineState(const RHIPipelineState* pso)
{
	if (m_impl->commandList == nullptr || pso == nullptr)
	{
		return;
	}

	const DX12PipelineState* dxPso = static_cast<const DX12PipelineState*>(pso);
	ID3D12PipelineState* pipelineState = dxPso->GetImpl()->pipelineState.Get();
	if (pipelineState == nullptr || pipelineState == m_pipelineState)
	{
		return;
	}

	m_impl->commandList->SetPipelineState(pipelineState);
	m_pipelineState = pipelineState;
}

void
DX12CommandList::SetRootSignature(const RHIRootSignature* rootSig)
{
	if (m_impl->commandList == nullptr || rootSig == nullptr)
	{
		return;
	}

	const DX12RootSignature* dxRootSig = static_cast<const DX12RootSignature*>(rootSig);
	ID3D12RootSignature* rootSignature = dxRootSig->GetImpl()->rootSignature.Get();
	if (rootSignature == nullptr || rootSignature == m_graphicsRootSignature)
	{
		return;
	}

	m_impl->commandList->SetGraphicsRootSignature(rootSignature);
	m_graphicsRootSignature = rootSignature;
}


void
DX12CommandList::SetDescriptorHeaps(std::span<const RHIDescriptorAllocator*> heaps)
{
	std::vector<ID3D12DescriptorHeap*> dxHeaps;
	dxHeaps.reserve(heaps.size());
	for (const RHIDescriptorAllocator* heap : heaps)
	{
		if (heap == nullptr)
		{
			continue;
		}
		const auto* dxHeap = static_cast<const DX12DescriptorAllocator*>(heap);
		dxHeaps.push_back(dxHeap->GetImpl()->heap.Get());
	}
	BindNativeDescriptorHeaps(dxHeaps);
}

void DX12CommandList::SetTransientDescriptorHeap(RHITransientDescriptorAllocator* heap)
{
	if (heap == nullptr || m_impl->commandList == nullptr)
	{
		return;
	}
	const auto* dxHeap = static_cast<DX12TransientDescriptorAllocator*>(heap);
	ID3D12DescriptorHeap* heaps[] = { dxHeap->GetImpl()->heap.Get() };
	BindNativeDescriptorHeaps(heaps);
}

void DX12CommandList::CopyBufferRegion(
	RHIBuffer* dstBuffer,
	size_t dstOffset,
	RHIUploadBuffer* srcUpload,
	size_t srcOffset,
	size_t numBytes)
{
	if (dstBuffer == nullptr || srcUpload == nullptr || m_impl->commandList == nullptr)
	{
		return;
	}

	ResourceImpl* dstResource = nullptr;
	if (auto* vertexBuffer = dynamic_cast<RHIVertexBuffer*>(dstBuffer))
	{
		dstResource = static_cast<DX12VertexBuffer*>(vertexBuffer)->GetBufferResourceImpl();
	}
	else if (auto* indexBuffer = dynamic_cast<RHIIndexBuffer*>(dstBuffer))
	{
		dstResource = static_cast<DX12IndexBuffer*>(indexBuffer)->GetBufferResourceImpl();
	}

	auto* src = static_cast<DX12UploadBuffer*>(srcUpload);
	if (dstResource == nullptr || dstResource->resource == nullptr || src->GetImpl()->resource == nullptr)
	{
		return;
	}

	m_impl->commandList->CopyBufferRegion(
		dstResource->resource.Get(),
		dstOffset,
		src->GetImpl()->resource.Get(),
		srcOffset,
		numBytes);
}

void DX12CommandList::CopyTextureRegion(
	RHITexture* dstTexture,
	uint32_t dstSubresource,
	RHIUploadBuffer* srcUpload,
	size_t srcOffset,
	uint32_t bytesPerRow,
	uint32_t numRows)
{
	if (dstTexture == nullptr || srcUpload == nullptr || m_impl->commandList == nullptr)
	{
		return;
	}

	auto* dst = static_cast<DX12Texture*>(dstTexture);
	auto* src = static_cast<DX12UploadBuffer*>(srcUpload);
	if (dst->GetResourceImpl()->resource == nullptr || src->GetImpl()->resource == nullptr)
	{
		return;
	}

	const uint32_t mipSlice = GetMipSlice(dstSubresource, dst->GetMipLevels());
	const uint32_t mipWidth = GetMipDimension(dst->GetWidth(), mipSlice);
	const uint32_t mipHeight = numRows != 0
		? numRows
		: GetMipDimension(dst->GetHeight(), mipSlice);

	D3D12_TEXTURE_COPY_LOCATION dstLocation = {};
	dstLocation.pResource = dst->GetResourceImpl()->resource.Get();
	dstLocation.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	dstLocation.SubresourceIndex = dstSubresource;

	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
	footprint.Footprint.Format = ToDxgiFormat(dst->GetFormat());
	footprint.Footprint.Width = mipWidth;
	footprint.Footprint.Height = mipHeight;
	footprint.Footprint.Depth = 1;
	footprint.Footprint.RowPitch = bytesPerRow;

	D3D12_TEXTURE_COPY_LOCATION srcLocation = {};
	srcLocation.pResource = src->GetImpl()->resource.Get();
	srcLocation.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	srcLocation.PlacedFootprint.Offset = srcOffset;
	srcLocation.PlacedFootprint.Footprint = footprint.Footprint;

	m_impl->commandList->CopyTextureRegion(&dstLocation, 0, 0, 0, &srcLocation, nullptr);
}

void
DX12CommandList::SetGraphicsRootDescriptorTable(uint32_t index, uint64_t baseDescriptor)
{
	if (m_impl->commandList)
	{
		D3D12_GPU_DESCRIPTOR_HANDLE handle = {};
		handle.ptr = baseDescriptor;
		m_impl->commandList->SetGraphicsRootDescriptorTable(index, handle);
	}
}

void DX12CommandList::SetGraphicsRootConstantBufferView(
	uint32_t rootParameterIndex,
	uint64_t gpuVirtualAddress)
{
	if (m_impl->commandList != nullptr && gpuVirtualAddress != 0)
	{
		m_impl->commandList->SetGraphicsRootConstantBufferView(rootParameterIndex, gpuVirtualAddress);
	}
}

void DX12CommandList::SetGraphicsRoot32BitConstants(
	uint32_t rootParameterIndex,
	uint32_t num32BitValues,
	const void* data,
	uint32_t destOffsetIn32BitValues)
{
	if (m_impl->commandList != nullptr && data != nullptr && num32BitValues > 0)
	{
		m_impl->commandList->SetGraphicsRoot32BitConstants(
			rootParameterIndex,
			num32BitValues,
			data,
			destOffsetIn32BitValues);
	}
}

void DX12CommandList::SetComputeRootSignature(const RHIRootSignature* rootSig)
{
	if (m_impl->commandList == nullptr || rootSig == nullptr)
	{
		return;
	}

	const DX12RootSignature* dxRootSig = static_cast<const DX12RootSignature*>(rootSig);
	ID3D12RootSignature* rootSignature = dxRootSig->GetImpl()->rootSignature.Get();
	if (rootSignature == nullptr || rootSignature == m_computeRootSignature)
	{
		return;
	}

	m_impl->commandList->SetComputeRootSignature(rootSignature);
	m_computeRootSignature = rootSignature;
}

void DX12CommandList::SetComputeRootDescriptorTable(uint32_t index, uint64_t baseDescriptor)
{
	if (m_impl->commandList)
	{
		D3D12_GPU_DESCRIPTOR_HANDLE handle = {};
		handle.ptr = baseDescriptor;
		m_impl->commandList->SetComputeRootDescriptorTable(index, handle);
	}
}

void DX12CommandList::SetComputeRootConstantBufferView(
	uint32_t rootParameterIndex,
	uint64_t gpuVirtualAddress)
{
	if (m_impl->commandList != nullptr && gpuVirtualAddress != 0)
	{
		m_impl->commandList->SetComputeRootConstantBufferView(rootParameterIndex, gpuVirtualAddress);
	}
}

void DX12CommandList::SetComputeRoot32BitConstants(
	uint32_t rootParameterIndex,
	uint32_t num32BitValues,
	const void* data,
	uint32_t destOffsetIn32BitValues)
{
	if (m_impl->commandList != nullptr && data != nullptr && num32BitValues > 0)
	{
		m_impl->commandList->SetComputeRoot32BitConstants(
			rootParameterIndex,
			num32BitValues,
			data,
			destOffsetIn32BitValues);
	}
}

void
DX12CommandList::IASetVertexBuffers(uint32_t startSlot, std::span<const RHIVertexBufferView> views)
{
	if (m_impl->commandList == nullptr || views.empty())
	{
		return;
	}

	if (startSlot >= kMaxVertexBufferSlots
		|| views.size() > kMaxVertexBufferSlots - startSlot)
	{
		LOG_ERROR(LogCategory::RHI, "IASetVertexBuffers exceeds the vertex buffer slot count");
		return;
	}

	bool matches = true;
	for (size_t viewIndex = 0; viewIndex < views.size(); ++viewIndex)
	{
		const RHIVertexBufferView& view = views[viewIndex];
		if (view.gpuAddress == 0 || view.sizeInBytes == 0 || view.strideInBytes == 0)
		{
			LOG_ERROR(LogCategory::RHI, "IASetVertexBuffers requires a non-empty vertex buffer view");
			return;
		}

		const uint32_t slot = startSlot + static_cast<uint32_t>(viewIndex);
		const RHIVertexBufferView& cached = m_vertexBuffers[slot];
		if (!m_vertexBufferBound[slot]
			|| cached.gpuAddress != view.gpuAddress
			|| cached.sizeInBytes != view.sizeInBytes
			|| cached.strideInBytes != view.strideInBytes)
		{
			matches = false;
		}
	}
	if (matches)
	{
		return;
	}

	std::array<D3D12_VERTEX_BUFFER_VIEW, kMaxVertexBufferSlots> dxViews{};
	for (size_t viewIndex = 0; viewIndex < views.size(); ++viewIndex)
	{
		const RHIVertexBufferView& view = views[viewIndex];
		dxViews[viewIndex].BufferLocation = view.gpuAddress;
		dxViews[viewIndex].SizeInBytes = view.sizeInBytes;
		dxViews[viewIndex].StrideInBytes = view.strideInBytes;
	}

	m_impl->commandList->IASetVertexBuffers(
		startSlot,
		static_cast<UINT>(views.size()),
		dxViews.data());
	for (size_t viewIndex = 0; viewIndex < views.size(); ++viewIndex)
	{
		const uint32_t slot = startSlot + static_cast<uint32_t>(viewIndex);
		m_vertexBuffers[slot] = views[viewIndex];
		m_vertexBufferBound[slot] = true;
	}
}

void
DX12CommandList::IASetIndexBuffer(const RHIIndexBufferView& view)
{
	if (m_impl->commandList == nullptr)
	{
		return;
	}

	if (view.gpuAddress == 0 || view.sizeInBytes == 0)
	{
		LOG_ERROR(LogCategory::RHI, "IASetIndexBuffer requires a non-empty index buffer view");
		return;
	}

	D3D12_INDEX_BUFFER_VIEW dxView{};
	dxView.BufferLocation = view.gpuAddress;
	dxView.SizeInBytes = view.sizeInBytes;
	switch (view.format)
	{
	case IndexFormat::R16_UINT:
		dxView.Format = DXGI_FORMAT_R16_UINT;
		break;
	case IndexFormat::R32_UINT:
		dxView.Format = DXGI_FORMAT_R32_UINT;
		break;
	default:
		LOG_ERROR(LogCategory::RHI, "Unsupported index format");
		return;
	}

	if (m_indexBufferBound
		&& m_indexBuffer.gpuAddress == view.gpuAddress
		&& m_indexBuffer.sizeInBytes == view.sizeInBytes
		&& m_indexBuffer.format == view.format)
	{
		return;
	}

	m_impl->commandList->IASetIndexBuffer(&dxView);
	m_indexBuffer = view;
	m_indexBufferBound = true;
}

void
DX12CommandList::IASetPrimitiveTopology(uint32_t topology)
{
	if (m_impl->commandList)
	{
		m_impl->commandList->IASetPrimitiveTopology(static_cast<D3D12_PRIMITIVE_TOPOLOGY>(topology));
	}
}

void
DX12CommandList::RSSetViewports(float x, float y, float w, float h)
{
	if (m_impl->commandList)
	{
		D3D12_VIEWPORT viewport = {};
		viewport.TopLeftX = x;
		viewport.TopLeftY = y;
		viewport.Width = w;
		viewport.Height = h;
		viewport.MinDepth = 0.0f;
		viewport.MaxDepth = 1.0f;
		m_impl->commandList->RSSetViewports(1, &viewport);
	}
}

void
DX12CommandList::RSSetScissorRects(int l, int t, int r, int b)
{
	if (m_impl->commandList)
	{
		D3D12_RECT scissorRect = {};
		scissorRect.left = l;
		scissorRect.top = t;
		scissorRect.right = r;
		scissorRect.bottom = b;
		m_impl->commandList->RSSetScissorRects(1, &scissorRect);
	}
}

void
DX12CommandList::OMSetRenderTargets(uint32_t numRTs, const RtvHandle rtvs, bool singleHandle, const DsvHandle dsv)
{
	if (m_impl->commandList)
	{
		const uint32_t renderTargetCount = numRTs < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT
			? numRTs
			: D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT;
		D3D12_CPU_DESCRIPTOR_HANDLE rtvHandles[D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
		for (uint32_t i = 0; i < renderTargetCount; ++i)
		{
			rtvHandles[i].ptr = rtvs.cpu.ptr + static_cast<SIZE_T>(i) * m_rtvDescriptorSize;
		}
		const D3D12_CPU_DESCRIPTOR_HANDLE* depthStencil = nullptr;
		D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = { dsv.cpu.ptr };
		if (dsv.cpu.ptr != 0)
		{
			depthStencil = &dsvHandle;
		}
		m_impl->commandList->OMSetRenderTargets(renderTargetCount, rtvHandles, singleHandle, depthStencil);
	}
}


void
DX12CommandList::ClearRenderTargetView(const RtvHandle rtv, const float color[4])
{
	if (m_impl->commandList)
	{
		D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = { rtv.cpu.ptr };
		m_impl->commandList->ClearRenderTargetView(rtvHandle, color, 0, nullptr);
	}
}

void
DX12CommandList::ClearDepthStencilView(const DsvHandle dsv, float depth, uint8_t stencil)
{
	if (m_impl->commandList)
	{
		D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = { dsv.cpu.ptr };
		m_impl->commandList->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, depth, stencil, 0, nullptr);
	}
}

void
DX12CommandList::DrawInstanced(
	uint32_t vertexCount,
	uint32_t instanceCount,
	uint32_t startVertex,
	uint32_t startInstance)
{
	if (m_impl->commandList)
	{
		m_impl->commandList->DrawInstanced(vertexCount, instanceCount, startVertex, startInstance);
	}
}

void
DX12CommandList::DrawIndexedInstanced(
	uint32_t indexCount,
	uint32_t instanceCount,
	uint32_t startIndex,
	int32_t baseVertex,
	uint32_t startInstance)
{
	if (m_impl->commandList)
	{
		m_impl->commandList->DrawIndexedInstanced(indexCount, instanceCount, startIndex, baseVertex, startInstance);
	}
}

void DX12CommandList::Dispatch(
	uint32_t threadGroupCountX,
	uint32_t threadGroupCountY,
	uint32_t threadGroupCountZ)
{
	if (m_impl->commandList)
	{
		m_impl->commandList->Dispatch(threadGroupCountX, threadGroupCountY, threadGroupCountZ);
	}
}

// Barrier
void
DX12CommandList::ResourceBarrier(RHIResource* resource, ERHIResourceState newState)
{
	if (!resource)
	{
		LOG_FATAL(LogCategory::RHI, "ResourceBarrier called with null resource");
		return;
	}
	resource->TransitionResource(newState, this);
}

void DX12CommandList::BeginDebugEvent(const char* name)
{
	DX12GpuMarkers::BeginEvent(m_impl != nullptr ? m_impl->commandList.Get() : nullptr, name);
}

void DX12CommandList::EndDebugEvent()
{
	DX12GpuMarkers::EndEvent(m_impl != nullptr ? m_impl->commandList.Get() : nullptr);
}
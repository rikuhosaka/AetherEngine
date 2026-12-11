#include "DX12GraphicsCommandList.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/RHI/Interface/RHIResource.h"
#include "Runtime/RHI/DX12/Command/CommandImpl.h"
#include "Runtime/RHI/DX12/Common/DX12Result.h"
#include "Runtime/RHI/DX12/Descriptor/AllocatorImpl.h"
#include "Runtime/RHI/DX12/Descriptor/DX12DescriptorAllocator.h"
#include "Runtime/RHI/DX12/Descriptor/DX12TransientDescriptorAllocator.h"
#include "Runtime/RHI/DX12/Device/DX12Device.h"
#include "Runtime/RHI/DX12/Device/DeviceImpl.h"
#include "Runtime/RHI/DX12/Pipeline/DX12PipelineState.h"
#include "Runtime/RHI/DX12/Pipeline/DX12RootSignature.h"
#include "Runtime/RHI/DX12/Pipeline/PipelineImpl.h"

#include <vector>

Result<std::unique_ptr<DX12GraphicsCommandList>> DX12GraphicsCommandList::Create(const DX12Device* dxDevice)
{
	return MakeResourceResult(
		std::unique_ptr<DX12GraphicsCommandList>(new DX12GraphicsCommandList(dxDevice)),
		"Failed to create graphics command list");
}

DX12GraphicsCommandList::DX12GraphicsCommandList(const DX12Device* dxDevice)
	: RHIGraphicsCommandList()
	, DX12CommandList(dxDevice, Type::Direct)
{
	if (dxDevice == nullptr || dxDevice->GetImpl() == nullptr || dxDevice->GetImpl()->device == nullptr)
	{
		return;
	}

	m_rtvDescriptorSize = dxDevice->GetImpl()->device->GetDescriptorHandleIncrementSize(
		D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
}

void DX12GraphicsCommandList::Reset()
{
	if (DX12CommandList::Reset())
	{
		InvalidateCachedState();
	}
}

void DX12GraphicsCommandList::Close()
{
	DX12CommandList::Close();
}

bool DX12GraphicsCommandList::IsRecording() const
{
	return DX12CommandList::IsRecording();
}

void DX12GraphicsCommandList::CopyBufferRegion(
	RHIBuffer* dstBuffer,
	size_t dstOffset,
	RHIUploadBuffer* srcUpload,
	size_t srcOffset,
	size_t numBytes)
{
	DX12CommandList::CopyBufferRegion(dstBuffer, dstOffset, srcUpload, srcOffset, numBytes);
}

void DX12GraphicsCommandList::CopyTextureRegion(
	RHITexture* dstTexture,
	uint32_t dstSubresource,
	RHIUploadBuffer* srcUpload,
	size_t srcOffset,
	uint32_t bytesPerRow,
	uint32_t numRows)
{
	DX12CommandList::CopyTextureRegion(
		dstTexture,
		dstSubresource,
		srcUpload,
		srcOffset,
		bytesPerRow,
		numRows);
}

void DX12GraphicsCommandList::ResourceBarrier(RHIResource* resource, ERHIResourceState newState)
{
	if (resource == nullptr)
	{
		LOG_FATAL(LogCategory::RHI, "ResourceBarrier called with null resource");
		return;
	}
	resource->TransitionResource(newState, this);
}

void DX12GraphicsCommandList::BeginDebugEvent(const char* name)
{
	DX12CommandList::BeginDebugEvent(name);
}

void DX12GraphicsCommandList::EndDebugEvent()
{
	DX12CommandList::EndDebugEvent();
}

void DX12GraphicsCommandList::InvalidateCachedState()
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

void DX12GraphicsCommandList::BindNativeDescriptorHeaps(std::span<ID3D12DescriptorHeap*> heaps)
{
	CommandListImpl* impl = GetImpl();
	if (impl == nullptr || impl->commandList == nullptr || heaps.empty())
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

	impl->commandList->SetDescriptorHeaps(static_cast<UINT>(heaps.size()), heaps.data());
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

void DX12GraphicsCommandList::SetPipelineState(const RHIPipelineState* pso)
{
	CommandListImpl* impl = GetImpl();
	if (impl == nullptr || impl->commandList == nullptr || pso == nullptr)
	{
		return;
	}

	const DX12PipelineState* dxPso = static_cast<const DX12PipelineState*>(pso);
	ID3D12PipelineState* pipelineState = dxPso->GetImpl()->pipelineState.Get();
	if (pipelineState == nullptr || pipelineState == m_pipelineState)
	{
		return;
	}

	impl->commandList->SetPipelineState(pipelineState);
	m_pipelineState = pipelineState;
}

void DX12GraphicsCommandList::SetRootSignature(const RHIRootSignature* rootSig)
{
	CommandListImpl* impl = GetImpl();
	if (impl == nullptr || impl->commandList == nullptr || rootSig == nullptr)
	{
		return;
	}

	const DX12RootSignature* dxRootSig = static_cast<const DX12RootSignature*>(rootSig);
	ID3D12RootSignature* rootSignature = dxRootSig->GetImpl()->rootSignature.Get();
	if (rootSignature == nullptr || rootSignature == m_graphicsRootSignature)
	{
		return;
	}

	impl->commandList->SetGraphicsRootSignature(rootSignature);
	m_graphicsRootSignature = rootSignature;
}

void DX12GraphicsCommandList::SetDescriptorHeaps(std::span<const RHIDescriptorAllocator*> heaps)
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

void DX12GraphicsCommandList::SetTransientDescriptorHeap(RHITransientDescriptorAllocator* heap)
{
	CommandListImpl* impl = GetImpl();
	if (heap == nullptr || impl == nullptr || impl->commandList == nullptr)
	{
		return;
	}
	const auto* dxHeap = static_cast<DX12TransientDescriptorAllocator*>(heap);
	ID3D12DescriptorHeap* heaps[] = { dxHeap->GetImpl()->heap.Get() };
	BindNativeDescriptorHeaps(heaps);
}

void DX12GraphicsCommandList::SetGraphicsRootDescriptorTable(uint32_t index, uint64_t baseDescriptor)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr)
	{
		D3D12_GPU_DESCRIPTOR_HANDLE handle = {};
		handle.ptr = baseDescriptor;
		impl->commandList->SetGraphicsRootDescriptorTable(index, handle);
	}
}

void DX12GraphicsCommandList::SetGraphicsRootConstantBufferView(
	uint32_t rootParameterIndex,
	uint64_t gpuVirtualAddress)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr && gpuVirtualAddress != 0)
	{
		impl->commandList->SetGraphicsRootConstantBufferView(rootParameterIndex, gpuVirtualAddress);
	}
}

void DX12GraphicsCommandList::SetGraphicsRoot32BitConstants(
	uint32_t rootParameterIndex,
	uint32_t num32BitValues,
	const void* data,
	uint32_t destOffsetIn32BitValues)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr && data != nullptr && num32BitValues > 0)
	{
		impl->commandList->SetGraphicsRoot32BitConstants(
			rootParameterIndex,
			num32BitValues,
			data,
			destOffsetIn32BitValues);
	}
}

void DX12GraphicsCommandList::SetComputeRootSignature(const RHIRootSignature* rootSig)
{
	CommandListImpl* impl = GetImpl();
	if (impl == nullptr || impl->commandList == nullptr || rootSig == nullptr)
	{
		return;
	}

	const DX12RootSignature* dxRootSig = static_cast<const DX12RootSignature*>(rootSig);
	ID3D12RootSignature* rootSignature = dxRootSig->GetImpl()->rootSignature.Get();
	if (rootSignature == nullptr || rootSignature == m_computeRootSignature)
	{
		return;
	}

	impl->commandList->SetComputeRootSignature(rootSignature);
	m_computeRootSignature = rootSignature;
}

void DX12GraphicsCommandList::SetComputeRootDescriptorTable(uint32_t index, uint64_t baseDescriptor)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr)
	{
		D3D12_GPU_DESCRIPTOR_HANDLE handle = {};
		handle.ptr = baseDescriptor;
		impl->commandList->SetComputeRootDescriptorTable(index, handle);
	}
}

void DX12GraphicsCommandList::SetComputeRootConstantBufferView(
	uint32_t rootParameterIndex,
	uint64_t gpuVirtualAddress)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr && gpuVirtualAddress != 0)
	{
		impl->commandList->SetComputeRootConstantBufferView(rootParameterIndex, gpuVirtualAddress);
	}
}

void DX12GraphicsCommandList::SetComputeRoot32BitConstants(
	uint32_t rootParameterIndex,
	uint32_t num32BitValues,
	const void* data,
	uint32_t destOffsetIn32BitValues)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr && data != nullptr && num32BitValues > 0)
	{
		impl->commandList->SetComputeRoot32BitConstants(
			rootParameterIndex,
			num32BitValues,
			data,
			destOffsetIn32BitValues);
	}
}

void DX12GraphicsCommandList::IASetVertexBuffers(uint32_t startSlot, std::span<const RHIVertexBufferView> views)
{
	CommandListImpl* impl = GetImpl();
	if (impl == nullptr || impl->commandList == nullptr || views.empty())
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

	impl->commandList->IASetVertexBuffers(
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

void DX12GraphicsCommandList::IASetIndexBuffer(const RHIIndexBufferView& view)
{
	CommandListImpl* impl = GetImpl();
	if (impl == nullptr || impl->commandList == nullptr)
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

	impl->commandList->IASetIndexBuffer(&dxView);
	m_indexBuffer = view;
	m_indexBufferBound = true;
}

void DX12GraphicsCommandList::IASetPrimitiveTopology(uint32_t topology)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr)
	{
		impl->commandList->IASetPrimitiveTopology(static_cast<D3D12_PRIMITIVE_TOPOLOGY>(topology));
	}
}

void DX12GraphicsCommandList::RSSetViewports(float x, float y, float w, float h)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr)
	{
		D3D12_VIEWPORT viewport = {};
		viewport.TopLeftX = x;
		viewport.TopLeftY = y;
		viewport.Width = w;
		viewport.Height = h;
		viewport.MinDepth = 0.0f;
		viewport.MaxDepth = 1.0f;
		impl->commandList->RSSetViewports(1, &viewport);
	}
}

void DX12GraphicsCommandList::RSSetScissorRects(int l, int t, int r, int b)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr)
	{
		D3D12_RECT scissorRect = {};
		scissorRect.left = l;
		scissorRect.top = t;
		scissorRect.right = r;
		scissorRect.bottom = b;
		impl->commandList->RSSetScissorRects(1, &scissorRect);
	}
}

void DX12GraphicsCommandList::OMSetRenderTargets(
	uint32_t numRTs,
	const RtvHandle rtvs,
	bool singleHandle,
	const DsvHandle dsv)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr)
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
		impl->commandList->OMSetRenderTargets(renderTargetCount, rtvHandles, singleHandle, depthStencil);
	}
}

void DX12GraphicsCommandList::ClearRenderTargetView(const RtvHandle rtv, const float color[4])
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr)
	{
		D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = { rtv.cpu.ptr };
		impl->commandList->ClearRenderTargetView(rtvHandle, color, 0, nullptr);
	}
}

void DX12GraphicsCommandList::ClearDepthStencilView(const DsvHandle dsv, float depth, uint8_t stencil)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr)
	{
		D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = { dsv.cpu.ptr };
		impl->commandList->ClearDepthStencilView(
			dsvHandle,
			D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL,
			depth,
			stencil,
			0,
			nullptr);
	}
}

void DX12GraphicsCommandList::DrawInstanced(
	uint32_t vertexCount,
	uint32_t instanceCount,
	uint32_t startVertex,
	uint32_t startInstance)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr)
	{
		impl->commandList->DrawInstanced(vertexCount, instanceCount, startVertex, startInstance);
	}
}

void DX12GraphicsCommandList::DrawIndexedInstanced(
	uint32_t indexCount,
	uint32_t instanceCount,
	uint32_t startIndex,
	int32_t baseVertex,
	uint32_t startInstance)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr)
	{
		impl->commandList->DrawIndexedInstanced(indexCount, instanceCount, startIndex, baseVertex, startInstance);
	}
}

void DX12GraphicsCommandList::Dispatch(
	uint32_t threadGroupCountX,
	uint32_t threadGroupCountY,
	uint32_t threadGroupCountZ)
{
	CommandListImpl* impl = GetImpl();
	if (impl != nullptr && impl->commandList != nullptr)
	{
		impl->commandList->Dispatch(threadGroupCountX, threadGroupCountY, threadGroupCountZ);
	}
}

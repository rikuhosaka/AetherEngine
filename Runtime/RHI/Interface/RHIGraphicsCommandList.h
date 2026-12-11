#pragma once

#include "Runtime/RHI/Common/RHIDescriptor.h"
#include "Runtime/RHI/Interface/RHIBufferView.h"
#include "Runtime/RHI/Interface/RHICommandList.h"

#include <span>

class RHIPipelineState;
class RHIRootSignature;
class RHIDescriptorAllocator;
class RHITransientDescriptorAllocator;

// Direct-queue command list: graphics and compute. Copy and barriers stay on RHICommandList.
class RHIGraphicsCommandList : public RHICommandList
{
public:
	virtual void SetPipelineState(const RHIPipelineState* pso) = 0;
	virtual void SetRootSignature(const RHIRootSignature* rootSig) = 0;

	virtual void SetDescriptorHeaps(std::span<const RHIDescriptorAllocator*> heaps) = 0;
	virtual void SetTransientDescriptorHeap(RHITransientDescriptorAllocator* heap) = 0;

	virtual void SetGraphicsRootDescriptorTable(uint32_t index, uint64_t baseDescriptor) = 0;
	virtual void SetGraphicsRootConstantBufferView(uint32_t rootParameterIndex, uint64_t gpuVirtualAddress) = 0;
	virtual void SetGraphicsRoot32BitConstants(
		uint32_t rootParameterIndex,
		uint32_t num32BitValues,
		const void* data,
		uint32_t destOffsetIn32BitValues = 0) = 0;
	virtual void SetComputeRootSignature(const RHIRootSignature* rootSig) = 0;
	virtual void SetComputeRootDescriptorTable(uint32_t index, uint64_t baseDescriptor) = 0;
	virtual void SetComputeRootConstantBufferView(uint32_t rootParameterIndex, uint64_t gpuVirtualAddress) = 0;
	virtual void SetComputeRoot32BitConstants(
		uint32_t rootParameterIndex,
		uint32_t num32BitValues,
		const void* data,
		uint32_t destOffsetIn32BitValues = 0) = 0;

	virtual void IASetVertexBuffers(uint32_t startSlot, std::span<const RHIVertexBufferView> views) = 0;
	virtual void IASetIndexBuffer(const RHIIndexBufferView& view) = 0;
	virtual void IASetPrimitiveTopology(uint32_t topology) = 0;

	virtual void RSSetViewports(float x, float y, float w, float h) = 0;
	virtual void RSSetScissorRects(int l, int t, int r, int b) = 0;

	virtual void OMSetRenderTargets(uint32_t numRTs, const RtvHandle rtvs, bool singleHandle, const DsvHandle dsv) = 0;

	virtual void ClearRenderTargetView(const RtvHandle rtv, const float color[4]) = 0;
	virtual void ClearDepthStencilView(const DsvHandle dsv, float depth, uint8_t stencil) = 0;

	virtual void DrawInstanced(
		uint32_t vertexCount,
		uint32_t instanceCount,
		uint32_t startVertex,
		uint32_t startInstance) = 0;
	virtual void DrawIndexedInstanced(
		uint32_t indexCount,
		uint32_t instanceCount,
		uint32_t startIndex,
		int32_t baseVertex,
		uint32_t startInstance) = 0;

	virtual void Dispatch(
		uint32_t threadGroupCountX,
		uint32_t threadGroupCountY,
		uint32_t threadGroupCountZ) = 0;

protected:
	RHIGraphicsCommandList() = default;
};

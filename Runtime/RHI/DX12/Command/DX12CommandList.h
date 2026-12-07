#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Interface/RHICommandList.h"

#include <array>
#include <memory>
#include <span>

struct ID3D12DescriptorHeap;
struct ID3D12PipelineState;
struct ID3D12RootSignature;

class DX12Device;
class CommandListImpl;
class ResourceImpl;

class DX12CommandList : public RHICommandList
{
public:
	~DX12CommandList() override;
	void Reset() override;
	void Close() override;
	[[nodiscard]] bool IsRecording() const override;

	// Pipeline
	void SetPipelineState(const RHIPipelineState* pso) override;
	void SetRootSignature(const RHIRootSignature* rootSig) override;

	// Descriptor / Resource
	void SetDescriptorHeaps(std::span<const RHIDescriptorAllocator*> heaps) override;
	void SetTransientDescriptorHeap(RHITransientDescriptorAllocator* heap) override;
	void CopyBufferRegion(
		RHIBuffer* dstBuffer,
		size_t dstOffset,
		RHIUploadBuffer* srcUpload,
		size_t srcOffset,
		size_t numBytes) override;
	void CopyTextureRegion(
		RHITexture* dstTexture,
		uint32_t dstSubresource,
		RHIUploadBuffer* srcUpload,
		size_t srcOffset,
		uint32_t bytesPerRow,
		uint32_t numRows) override;
	void SetGraphicsRootDescriptorTable(uint32_t index, uint64_t baseDescriptor) override;
	void SetGraphicsRootConstantBufferView(uint32_t rootParameterIndex, uint64_t gpuVirtualAddress) override;
	void SetGraphicsRoot32BitConstants(
		uint32_t rootParameterIndex,
		uint32_t num32BitValues,
		const void* data,
		uint32_t destOffsetIn32BitValues = 0) override;
	void SetComputeRootSignature(const RHIRootSignature* rootSig) override;
	void SetComputeRootDescriptorTable(uint32_t index, uint64_t baseDescriptor) override;
	void SetComputeRootConstantBufferView(uint32_t rootParameterIndex, uint64_t gpuVirtualAddress) override;
	void SetComputeRoot32BitConstants(
		uint32_t rootParameterIndex,
		uint32_t num32BitValues,
		const void* data,
		uint32_t destOffsetIn32BitValues = 0) override;

	// Input Assembler
	void IASetVertexBuffers(uint32_t startSlot, std::span<const RHIVertexBufferView> views) override;
	void IASetIndexBuffer(const RHIIndexBufferView& view) override;
	void IASetPrimitiveTopology(uint32_t topology) override;

	// Rasterizer
	void RSSetViewports(float x, float y, float w, float h) override;
	void RSSetScissorRects(int l, int t, int r, int b) override;

	// Output Merger
	void OMSetRenderTargets(uint32_t numRTs, const RtvHandle rtvs, bool singleHandle, const DsvHandle dsv) override;

	// Clear
	void ClearRenderTargetView(const RtvHandle rtv, const float color[4]) override;
	void ClearDepthStencilView(const DsvHandle dsv, float depth, uint8_t stencil) override;

	// Draw
	void DrawInstanced(
		uint32_t vertexCount,
		uint32_t instanceCount,
		uint32_t startVertex,
		uint32_t startInstance) override;
	void DrawIndexedInstanced(
		uint32_t indexCount,
		uint32_t instanceCount,
		uint32_t startIndex,
		int32_t baseVertex,
		uint32_t startInstance) override;
	void Dispatch(
		uint32_t threadGroupCountX,
		uint32_t threadGroupCountY,
		uint32_t threadGroupCountZ) override;

	// Barrier
	void ResourceBarrier(RHIResource* resource, ERHIResourceState stateAfter) override;

	void BeginDebugEvent(const char* name) override;
	void EndDebugEvent() override;

	[[nodiscard]] bool IsValid() const;

private:
	DX12CommandList(const DX12Device* dxDevice);

	static Result<std::unique_ptr<DX12CommandList>> Create(const DX12Device* dxDevice);

	static constexpr uint32_t kMaxVertexBufferSlots = 8;
	static constexpr uint32_t kMaxDescriptorHeaps = 2;

	std::unique_ptr<CommandListImpl> m_impl = nullptr;
	uint32_t m_rtvDescriptorSize = 0;
	bool m_isRecording = false;

	ID3D12PipelineState* m_pipelineState = nullptr;
	ID3D12RootSignature* m_graphicsRootSignature = nullptr;
	ID3D12RootSignature* m_computeRootSignature = nullptr;
	std::array<ID3D12DescriptorHeap*, kMaxDescriptorHeaps> m_descriptorHeaps{};
	uint32_t m_descriptorHeapCount = 0;
	std::array<RHIVertexBufferView, kMaxVertexBufferSlots> m_vertexBuffers{};
	std::array<bool, kMaxVertexBufferSlots> m_vertexBufferBound{};
	RHIIndexBufferView m_indexBuffer{};
	bool m_indexBufferBound = false;

	void InvalidateCachedState();
	void BindNativeDescriptorHeaps(std::span<ID3D12DescriptorHeap*> heaps);

	CommandListImpl* GetImpl() const;

	friend class DX12Device;
	friend class DX12CommandQueue;
	friend class DX12ImGui;
	friend class RHIResource;
	friend class ResourceImpl;
};

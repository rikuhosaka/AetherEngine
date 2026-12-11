#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Common/RHIResource.h"
#include "Runtime/RHI/Common/RHIDescriptor.h"
#include "Runtime/RHI/Common/RHITexture.h"
#include "Runtime/RHI/Common/RHIPipeline.h"
#include "Runtime/RHI/Common/RHIInput.h"
#include "Runtime/RHI/Common/RHIRootSignatureLayout.h"
#include "Runtime/RHI/Interface/RHIImGui.h"

#include <cstddef>
#include <memory>
#include <span>

class RHISwapChain;
class RHICommandList;
class RHIGraphicsCommandList;
class RHICopyCommandList;
class RHICommandQueue;
class RHIVertexShader;
class RHIPixelShader;
class RHIComputeShader;
class RHIBuffer;
class RHIVertexBuffer;
class RHIIndexBuffer;
class RHIConstantBuffer;
class RHIStructuredBuffer;
class RHITexture;
class RHIDescriptorAllocator;
class RHITransientDescriptorAllocator;
class RHIBindlessTextureAllocator;
class RHIDSVAllocator;
class RHIRTVAllocator;
class RHIUploadBuffer;
class RHIStagingUploader;
class RHIRootSignature;
class RHIPipelineState;
class RHIFence;

class RHIDevice
{
public:
	virtual ~RHIDevice() = default;
	virtual Result<void> Initialize() = 0;

	// Resource Command Creation
	virtual Result<std::unique_ptr<RHIGraphicsCommandList>> CreateCommandList() = 0;
	virtual Result<std::unique_ptr<RHICopyCommandList>> CreateCopyCommandList() = 0;
	virtual Result<std::unique_ptr<RHICommandQueue>> CreateCommandQueue() = 0;
	virtual Result<std::unique_ptr<RHICommandQueue>> CreateCopyCommandQueue() = 0;
	virtual Result<std::unique_ptr<RHISwapChain>> CreateSwapChain(
		HWND hwnd,
		uint32_t width,
		uint32_t height,
		uint32_t bufferCount,
		const RHICommandQueue* commandQueue) = 0;

	// Resource Creation
	virtual Result<std::unique_ptr<RHIVertexBuffer>> CreateVertexBuffer(
		const RHIBufferDesc& bufferDesc,
		uint32_t stride) = 0;
	virtual Result<std::unique_ptr<RHIIndexBuffer>> CreateIndexBuffer(
		const RHIBufferDesc& bufferDesc,
		IndexFormat indexFormat) = 0;
	virtual Result<std::unique_ptr<RHIConstantBuffer>> CreateConstantBuffer(
		const RHIBufferDesc& bufferDesc) = 0;
	virtual Result<std::unique_ptr<RHIStructuredBuffer>> CreateStructuredBuffer(
		const RHIBufferDesc& bufferDesc) = 0;
	virtual Result<std::unique_ptr<RHITexture>> CreateTexture(const RHITextureDesc& desc) = 0;

	virtual Result<std::unique_ptr<RHIVertexShader>> CreateVertexShader(
		std::span<const std::byte> bytecode) = 0;
	virtual Result<std::unique_ptr<RHIPixelShader>> CreatePixelShader(
		std::span<const std::byte> bytecode) = 0;
	virtual Result<std::unique_ptr<RHIComputeShader>> CreateComputeShader(
		std::span<const std::byte> bytecode) = 0;

	virtual Result<CbvSrvUavHandle> CreateShaderResourceView(
		RHITexture* texture,
		RHIDescriptorAllocator* allocator) = 0;
	virtual Result<CbvSrvUavHandle> CreateUnorderedAccessView(
		RHITexture* texture,
		RHIDescriptorAllocator* allocator) = 0;

	virtual void WriteShaderResourceView(RHITexture* texture, CpuDescHandle destCpuHandle) = 0;
	virtual void WriteShaderResourceView2DArray(RHITexture* texture, CpuDescHandle destCpuHandle) = 0;
	virtual void WriteUnorderedAccessView(
		RHITexture* texture,
		CpuDescHandle destCpuHandle,
		uint32_t mipSlice = 0) = 0;
	virtual void WriteNullShaderResourceView(CpuDescHandle destCpuHandle) = 0;
	virtual void WriteNullCubeShaderResourceView(CpuDescHandle destCpuHandle) = 0;
	virtual void WriteNullUnorderedAccessView(CpuDescHandle destCpuHandle) = 0;
	virtual void WriteRenderTargetView(RHITexture* texture, RtvHandle dest) = 0;
	virtual void WriteDepthStencilView(RHITexture* texture, DsvHandle dest) = 0;
	virtual void WriteConstantBufferView(
		RHIBuffer* buffer,
		CpuDescHandle destCpuHandle,
		uint32_t bufferSizeInBytes) = 0;

	virtual void WriteConstantBufferView(
		RHIUploadBuffer* upload,
		size_t offset,
		uint32_t sizeInBytes,
		CpuDescHandle destCpuHandle) = 0;

	// Descriptor Creation
	virtual Result<std::unique_ptr<RHIDescriptorAllocator>> CreateDescriptorAllocator(
		uint32_t numDescriptors) = 0;
	virtual Result<std::unique_ptr<RHITransientDescriptorAllocator>> CreateTransientDescriptorAllocator(
		uint32_t numDescriptors) = 0;
	virtual Result<std::unique_ptr<RHIBindlessTextureAllocator>> CreateBindlessTextureAllocator(
		uint32_t persistentCount,
		uint32_t transientCountPerFrame,
		uint32_t frameCount) = 0;
	virtual Result<std::unique_ptr<RHIDSVAllocator>> CreateDSVAllocator(uint32_t numDescriptors) = 0;
	virtual Result<std::unique_ptr<RHIRTVAllocator>> CreateRTVAllocator(uint32_t numDescriptors) = 0;

	// Upload / frame-local buffers
	virtual Result<std::unique_ptr<RHIUploadBuffer>> CreateUploadBuffer(size_t capacityInBytes) = 0;
	virtual Result<std::unique_ptr<RHIStagingUploader>> CreateStagingUploader(size_t capacityInBytes) = 0;

	// Pipeline Creation
	virtual Result<std::unique_ptr<RHIRootSignature>> CreateRootSignature(
		const RHIRootSignatureLayout& layout) = 0;
	virtual Result<std::unique_ptr<RHIPipelineState>> CreatePipelineState(
		const RHIPipelineDesc& pipelineDesc) = 0;
	virtual Result<std::unique_ptr<RHIPipelineState>> CreateComputePipelineState(
		const RHIComputePipelineDesc& pipelineDesc) = 0;

	// Sync Creation
	virtual Result<std::unique_ptr<RHIFence>> CreateFence() = 0;

	virtual Result<std::unique_ptr<RHIImGui>> CreateImGui(const RHIImGuiDesc& desc) = 0;
};

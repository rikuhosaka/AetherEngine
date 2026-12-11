#include "DX12Device.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/DX12/Device/DeviceImpl.h"
#include "Runtime/RHI/DX12/Command/DX12CopyCommandList.h"
#include "Runtime/RHI/DX12/Command/DX12GraphicsCommandList.h"
#include "Runtime/RHI/DX12/Command/DX12CommandQueue.h"
#include "Runtime/RHI/DX12/Command/DX12SwapChain.h"
#include "Runtime/RHI/DX12/Memory/DX12Buffer.h"
#include "Runtime/RHI/DX12/Memory/DX12StagingUploader.h"
#include "Runtime/RHI/DX12/Memory/DX12UploadBuffer.h"
#include "Runtime/RHI/DX12/Resource/DX12Texture.h"
#include "Runtime/RHI/DX12/Resource/DX12VertexShader.h"
#include "Runtime/RHI/DX12/Resource/DX12PixelShader.h"
#include "Runtime/RHI/DX12/Resource/DX12ComputeShader.h"
#include "Runtime/RHI/DX12/Common/DX12Format.h"
#include "Runtime/RHI/DX12/Resource/ResourceImpl.h"
#include "Runtime/RHI/DX12/Descriptor/DX12DescriptorAllocator.h"
#include "Runtime/RHI/DX12/Descriptor/DX12TransientDescriptorAllocator.h"
#include "Runtime/RHI/DX12/Descriptor/DX12BindlessTextureAllocator.h"
#include "Runtime/RHI/DX12/Descriptor/DX12DSVAllocator.h"
#include "Runtime/RHI/DX12/Descriptor/DX12RTVAllocator.h"
#include "Runtime/RHI/DX12/Pipeline/DX12RootSignature.h"
#include "Runtime/RHI/DX12/Pipeline/DX12PipelineState.h"
#include "Runtime/RHI/DX12/Sync/DX12Fence.h"
#include "Runtime/RHI/DX12/ImGui/DX12ImGui.h"
#include "Runtime/RHI/DX12/Common/DX12Result.h"
#include "Runtime/RHI/DX12/Debug/DX12Debug.h"
#include "Runtime/RHI/DX12/Debug/DX12GpuNaming.h"
#include "Runtime/RHI/DX12/Debug/DX12Dred.h"
#include "Runtime/RHI/DX12/Debug/DX12DebugSettings.h"
#include "Runtime/RHI/DX12/Debug/DX12Pix.h"
#include "Runtime/RHI/DX12/Memory/DX12DeferredDeletionQueue.h"
#include "Runtime/RHI/DX12/Sync/DX12Fence.h"
#include "Runtime/RHI/DX12/Sync/FenceImpl.h"

namespace
{
void FillShaderResourceViewDesc(D3D12_SHADER_RESOURCE_VIEW_DESC& srvDesc, const DX12Texture& texture)
{
	srvDesc = {};
	srvDesc.Format = ToDxgiFormat(texture.GetShaderResourceViewFormat());
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	if (texture.IsCubeMap())
	{
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
		srvDesc.TextureCube.MostDetailedMip = 0;
		srvDesc.TextureCube.MipLevels = texture.GetMipLevels();
		srvDesc.TextureCube.ResourceMinLODClamp = 0.0f;
		return;
	}

	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Texture2D.MostDetailedMip = 0;
	srvDesc.Texture2D.MipLevels = texture.GetMipLevels();
	srvDesc.Texture2D.PlaneSlice = 0;
	srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
}

void FillTexture2DArrayShaderResourceViewDesc(
	D3D12_SHADER_RESOURCE_VIEW_DESC& srvDesc,
	const DX12Texture& texture)
{
	srvDesc = {};
	srvDesc.Format = ToDxgiFormat(texture.GetShaderResourceViewFormat());
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
	srvDesc.Texture2DArray.MostDetailedMip = 0;
	srvDesc.Texture2DArray.MipLevels = texture.GetMipLevels();
	srvDesc.Texture2DArray.FirstArraySlice = 0;
	srvDesc.Texture2DArray.ArraySize = texture.GetArraySize() > 0 ? texture.GetArraySize() : 1u;
	srvDesc.Texture2DArray.PlaneSlice = 0;
	srvDesc.Texture2DArray.ResourceMinLODClamp = 0.0f;
}

void FillUnorderedAccessViewDesc(
	D3D12_UNORDERED_ACCESS_VIEW_DESC& uavDesc,
	const DX12Texture& texture,
	uint32_t mipSlice)
{
	uavDesc = {};
	uavDesc.Format = ToDxgiFormat(texture.GetShaderResourceViewFormat());
	const uint32_t arraySize = texture.GetArraySize() > 0 ? texture.GetArraySize() : 1u;
	if (arraySize > 1 || texture.IsCubeMap())
	{
		uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
		uavDesc.Texture2DArray.MipSlice = mipSlice;
		uavDesc.Texture2DArray.FirstArraySlice = 0;
		uavDesc.Texture2DArray.ArraySize = arraySize;
		uavDesc.Texture2DArray.PlaneSlice = 0;
		return;
	}

	uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
	uavDesc.Texture2D.MipSlice = mipSlice;
	uavDesc.Texture2D.PlaneSlice = 0;
}
} // namespace

DeviceImpl* DX12Device::GetImpl() const
{
	return m_impl.get();
}

DX12Device::DX12Device()
	: m_deletionQueue(std::make_unique<DX12DeferredDeletionQueue>())
{
}

DX12Device::~DX12Device()
{
	if (m_deletionQueue)
	{
		m_deletionQueue->Drain();
	}
	DX12Debug::DetachDevice();
	DX12Debug::DetachFactory();
	if (m_impl)
	{
		m_impl->device = nullptr;
		m_impl->factory = nullptr;
		m_impl = nullptr;
	}
}

namespace
{
DX12Fence* AsDx12Fence(RHIFence* fence)
{
	return static_cast<DX12Fence*>(fence);
}
} // namespace

void DX12Device::AdvanceDeferredDeletionFence(RHIFence* fence)
{
	DX12Fence* dxFence = AsDx12Fence(fence);
	if (dxFence == nullptr || dxFence->GetImpl() == nullptr)
	{
		return;
	}

	m_pendingDeletionFence = dxFence->GetImpl()->currentFenceValue + 1;
}

void DX12Device::CommitDeferredDeletionFence(uint64_t signaledFenceValue)
{
	if (signaledFenceValue == 0)
	{
		return;
	}

	m_pendingDeletionFence = signaledFenceValue;
}

void DX12Device::RevertDeferredDeletionFence(RHIFence* fence)
{
	DX12Fence* dxFence = AsDx12Fence(fence);
	if (dxFence == nullptr || dxFence->GetImpl() == nullptr)
	{
		return;
	}

	m_pendingDeletionFence = dxFence->GetImpl()->currentFenceValue;
}

void DX12Device::FlushDeferredDeletions(RHIFence* fence)
{
	if (m_deletionQueue == nullptr)
	{
		return;
	}

	m_deletionQueue->Flush(AsDx12Fence(fence));
}

void DX12Device::DrainDeferredDeletions()
{
	if (m_deletionQueue == nullptr)
	{
		return;
	}

	m_deletionQueue->Drain();
}

void DX12Device::DeferRelease(ID3D12Resource* resource) const
{
	if (resource == nullptr)
	{
		return;
	}

	ComPtr<ID3D12Resource> owned;
	owned.Attach(resource);
	if (m_deletionQueue == nullptr)
	{
		return;
	}

	m_deletionQueue->Enqueue(m_pendingDeletionFence, std::move(owned));
}

Result<void> DX12Device::Initialize()
{
	DX12Debug::Initialize(DX12DebugSettingsData::Get());
	DX12Pix::Initialize();

	const UINT flagsDXGI = DX12Debug::GetDxgiFactoryFlags();
	D3D_FEATURE_LEVEL levels[] = {
		D3D_FEATURE_LEVEL_12_1,
		D3D_FEATURE_LEVEL_12_0,
		D3D_FEATURE_LEVEL_11_1,
		D3D_FEATURE_LEVEL_11_0,
	};
	ComPtr<IDXGIFactory6> dxgiFactory;
	auto result = CreateDXGIFactory2(flagsDXGI, IID_PPV_ARGS(&dxgiFactory));
	if (FAILED(result))
	{
		return FailRuntime(LogCategory::RHI, ErrorCode::DeviceLost,
			"Failed to create DXGIFactory");
	}
	if (DX12Debug::IsEnabled())
	{
		DX12Debug::LogAdapters(dxgiFactory.Get());
	}

	DX12Debug::AttachFactory(dxgiFactory.Get());

	ComPtr<IDXGIAdapter1> adapter;
	ComPtr<ID3D12Device> device;
	D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;
	for (UINT adapterIndex = 0;; ++adapterIndex)
	{
		ComPtr<IDXGIAdapter1> candidate;
		const HRESULT enumResult = dxgiFactory->EnumAdapterByGpuPreference(
			adapterIndex,
			DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
			IID_PPV_ARGS(&candidate));
		if (enumResult == DXGI_ERROR_NOT_FOUND)
		{
			break;
		}
		if (FAILED(enumResult))
		{
			return FailRuntime(LogCategory::RHI, ErrorCode::DeviceLost,
				"Failed to enumerate DXGI adapters");
		}

		DXGI_ADAPTER_DESC1 desc{};
		if (FAILED(candidate->GetDesc1(&desc)))
		{
			continue;
		}
		if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
		{
			continue;
		}

		for (const D3D_FEATURE_LEVEL level : levels)
		{
			if (SUCCEEDED(D3D12CreateDevice(candidate.Get(), level, IID_PPV_ARGS(&device))))
			{
				adapter = std::move(candidate);
				featureLevel = level;
				break;
			}
		}
		if (device)
		{
			break;
		}
	}
	if (!adapter || !device)
	{
		return FailRuntime(LogCategory::RHI, ErrorCode::DeviceLost,
			"Failed to create D3D12 device");
	}
	m_impl = std::make_unique<DeviceImpl>();
	m_impl->device = device;
	m_impl->factory = dxgiFactory;

	DX12Debug::AttachDevice(device.Get());
	DX12Dred::ConfigureDevice(device.Get());
	DX12GpuNaming::SetName(device.Get(), "Device/D3D12");

	(void)featureLevel;
	return MakeOk();
}

Result<std::unique_ptr<RHIGraphicsCommandList>> DX12Device::CreateCommandList()
{
	return CastResourceResult<RHIGraphicsCommandList, DX12GraphicsCommandList>(DX12GraphicsCommandList::Create(this));
}

Result<std::unique_ptr<RHICopyCommandList>> DX12Device::CreateCopyCommandList()
{
	return CastResourceResult<RHICopyCommandList, DX12CopyCommandList>(DX12CopyCommandList::Create(this));
}

Result<std::unique_ptr<RHICommandQueue>> DX12Device::CreateCommandQueue()
{
	return CastResourceResult<RHICommandQueue, DX12CommandQueue>(DX12CommandQueue::Create(this));
}

Result<std::unique_ptr<RHICommandQueue>> DX12Device::CreateCopyCommandQueue()
{
	return CastResourceResult<RHICommandQueue, DX12CommandQueue>(DX12CommandQueue::CreateCopy(this));
}

Result<std::unique_ptr<RHISwapChain>> DX12Device::CreateSwapChain(
	HWND hwnd,
	uint32_t width,
	uint32_t height,
	uint32_t bufferCount,
	const RHICommandQueue* commandQueue)
{
	return CastResourceResult<RHISwapChain, DX12SwapChain>(
		DX12SwapChain::Create(
			hwnd,
			width,
			height,
			bufferCount,
			static_cast<const DX12CommandQueue*>(commandQueue),
			this));
}

Result<std::unique_ptr<RHIVertexBuffer>> DX12Device::CreateVertexBuffer(
	const RHIBufferDesc& desc,
	uint32_t stride)
{
	return CastResourceResult<RHIVertexBuffer, DX12VertexBuffer>(DX12VertexBuffer::Create(desc, stride, this));
}

Result<std::unique_ptr<RHIIndexBuffer>> DX12Device::CreateIndexBuffer(
	const RHIBufferDesc& desc,
	IndexFormat indexFormat)
{
	return CastResourceResult<RHIIndexBuffer, DX12IndexBuffer>(DX12IndexBuffer::Create(desc, indexFormat, this));
}

Result<std::unique_ptr<RHIConstantBuffer>> DX12Device::CreateConstantBuffer(const RHIBufferDesc& desc)
{
	return CastResourceResult<RHIConstantBuffer, DX12ConstantBuffer>(DX12ConstantBuffer::Create(desc, this));
}

Result<std::unique_ptr<RHIStructuredBuffer>> DX12Device::CreateStructuredBuffer(const RHIBufferDesc& desc)
{
	return CastResourceResult<RHIStructuredBuffer, DX12StructuredBuffer>(DX12StructuredBuffer::Create(desc, this));
}

Result<std::unique_ptr<RHITexture>> DX12Device::CreateTexture(const RHITextureDesc& desc)
{
	return CastResourceResult<RHITexture, DX12Texture>(DX12Texture::Create(desc, this));
}

Result<std::unique_ptr<RHIVertexShader>> DX12Device::CreateVertexShader(std::span<const std::byte> bytecode)
{
	return CastResourceResult<RHIVertexShader, DX12VertexShader>(DX12VertexShader::Create(bytecode));
}

Result<std::unique_ptr<RHIPixelShader>> DX12Device::CreatePixelShader(std::span<const std::byte> bytecode)
{
	return CastResourceResult<RHIPixelShader, DX12PixelShader>(DX12PixelShader::Create(bytecode));
}

Result<std::unique_ptr<RHIComputeShader>> DX12Device::CreateComputeShader(std::span<const std::byte> bytecode)
{
	return CastResourceResult<RHIComputeShader, DX12ComputeShader>(DX12ComputeShader::Create(bytecode));
}

Result<CbvSrvUavHandle> DX12Device::CreateShaderResourceView(
	RHITexture* texture,
	RHIDescriptorAllocator* allocator)
{
	if (texture == nullptr || allocator == nullptr)
	{
		return FailInternal<CbvSrvUavHandle>(LogCategory::RHI, ErrorCode::InvalidArgument,
			"Texture or allocator is null");
	}

	auto* dxTexture = static_cast<DX12Texture*>(texture);
	auto* dxAllocator = static_cast<DX12DescriptorAllocator*>(allocator);
	ResourceImpl* resource = dxTexture->GetResourceImpl();
	if (resource == nullptr || resource->resource == nullptr)
	{
		return FailRuntime<CbvSrvUavHandle>(LogCategory::RHI, ErrorCode::InvalidArgument,
			"Texture resource is invalid");
	}

	const uint32_t index = dxAllocator->Allocate();
	if (index == UINT32_MAX)
	{
		return MakeFail<CbvSrvUavHandle>(
			ErrorCode::ResourceCreationFailed,
			"Failed to allocate shader resource view descriptor");
	}

	const CpuDescHandle cpuHandle = dxAllocator->GetCpuHandle(index);
	const GpuDescHandle gpuHandle = dxAllocator->GetGpuHandle(index);

	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	FillShaderResourceViewDesc(srvDesc, *dxTexture);

	ID3D12Device* device = GetImpl()->device.Get();
	device->CreateShaderResourceView(
		resource->resource.Get(),
		&srvDesc,
		{ cpuHandle.ptr });

	return MakeOk(CbvSrvUavHandle{ cpuHandle, gpuHandle });
}

Result<CbvSrvUavHandle> DX12Device::CreateUnorderedAccessView(
	RHITexture* texture,
	RHIDescriptorAllocator* allocator)
{
	if (texture == nullptr || allocator == nullptr)
	{
		return FailInternal<CbvSrvUavHandle>(LogCategory::RHI, ErrorCode::InvalidArgument,
			"Texture or allocator is null");
	}

	auto* dxTexture = static_cast<DX12Texture*>(texture);
	auto* dxAllocator = static_cast<DX12DescriptorAllocator*>(allocator);
	ResourceImpl* resource = dxTexture->GetResourceImpl();
	if (resource == nullptr || resource->resource == nullptr)
	{
		return FailRuntime<CbvSrvUavHandle>(LogCategory::RHI, ErrorCode::InvalidArgument,
			"Texture resource is invalid");
	}

	const uint32_t index = dxAllocator->Allocate();
	if (index == UINT32_MAX)
	{
		return MakeFail<CbvSrvUavHandle>(
			ErrorCode::ResourceCreationFailed,
			"Failed to allocate unordered access view descriptor");
	}

	const CpuDescHandle cpuHandle = dxAllocator->GetCpuHandle(index);
	const GpuDescHandle gpuHandle = dxAllocator->GetGpuHandle(index);

	D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc{};
	FillUnorderedAccessViewDesc(uavDesc, *dxTexture, 0);

	ID3D12Device* device = GetImpl()->device.Get();
	device->CreateUnorderedAccessView(
		resource->resource.Get(),
		nullptr,
		&uavDesc,
		{ cpuHandle.ptr });

	return MakeOk(CbvSrvUavHandle{ cpuHandle, gpuHandle });
}

void DX12Device::WriteShaderResourceView(RHITexture* texture, CpuDescHandle destCpuHandle)
{
	if (texture == nullptr || destCpuHandle.ptr == 0)
	{
		return;
	}

	auto* dxTexture = static_cast<DX12Texture*>(texture);
	ResourceImpl* resource = dxTexture->GetResourceImpl();
	if (resource == nullptr || resource->resource == nullptr)
	{
		return;
	}

	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	FillShaderResourceViewDesc(srvDesc, *dxTexture);

	GetImpl()->device->CreateShaderResourceView(
		resource->resource.Get(),
		&srvDesc,
		{ destCpuHandle.ptr });
}

void DX12Device::WriteShaderResourceView2DArray(RHITexture* texture, CpuDescHandle destCpuHandle)
{
	if (texture == nullptr || destCpuHandle.ptr == 0)
	{
		return;
	}

	auto* dxTexture = static_cast<DX12Texture*>(texture);
	ResourceImpl* resource = dxTexture->GetResourceImpl();
	if (resource == nullptr || resource->resource == nullptr)
	{
		return;
	}

	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	FillTexture2DArrayShaderResourceViewDesc(srvDesc, *dxTexture);

	GetImpl()->device->CreateShaderResourceView(
		resource->resource.Get(),
		&srvDesc,
		{ destCpuHandle.ptr });
}

void DX12Device::WriteUnorderedAccessView(
	RHITexture* texture,
	CpuDescHandle destCpuHandle,
	uint32_t mipSlice)
{
	if (texture == nullptr || destCpuHandle.ptr == 0)
	{
		return;
	}

	auto* dxTexture = static_cast<DX12Texture*>(texture);
	ResourceImpl* resource = dxTexture->GetResourceImpl();
	if (resource == nullptr || resource->resource == nullptr)
	{
		return;
	}

	D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc{};
	FillUnorderedAccessViewDesc(uavDesc, *dxTexture, mipSlice);

	GetImpl()->device->CreateUnorderedAccessView(
		resource->resource.Get(),
		nullptr,
		&uavDesc,
		{ destCpuHandle.ptr });
}

void DX12Device::WriteNullShaderResourceView(CpuDescHandle destCpuHandle)
{
	if (destCpuHandle.ptr == 0)
	{
		return;
	}

	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Texture2D.MostDetailedMip = 0;
	srvDesc.Texture2D.MipLevels = 1;
	srvDesc.Texture2D.PlaneSlice = 0;
	srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;

	GetImpl()->device->CreateShaderResourceView(nullptr, &srvDesc, { destCpuHandle.ptr });
}

void DX12Device::WriteNullCubeShaderResourceView(CpuDescHandle destCpuHandle)
{
	if (destCpuHandle.ptr == 0)
	{
		return;
	}

	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.TextureCube.MostDetailedMip = 0;
	srvDesc.TextureCube.MipLevels = 1;
	srvDesc.TextureCube.ResourceMinLODClamp = 0.0f;

	GetImpl()->device->CreateShaderResourceView(nullptr, &srvDesc, { destCpuHandle.ptr });
}

void DX12Device::WriteNullUnorderedAccessView(CpuDescHandle destCpuHandle)
{
	if (destCpuHandle.ptr == 0)
	{
		return;
	}

	D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc{};
	uavDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
	uavDesc.Texture2D.MipSlice = 0;
	uavDesc.Texture2D.PlaneSlice = 0;

	GetImpl()->device->CreateUnorderedAccessView(nullptr, nullptr, &uavDesc, { destCpuHandle.ptr });
}

void DX12Device::WriteRenderTargetView(RHITexture* texture, RtvHandle dest)
{
	if (texture == nullptr || dest.cpu.ptr == 0)
	{
		return;
	}

	auto* dxTexture = static_cast<DX12Texture*>(texture);
	ResourceImpl* resource = dxTexture->GetResourceImpl();
	if (resource == nullptr || resource->resource == nullptr)
	{
		return;
	}

	D3D12_RENDER_TARGET_VIEW_DESC rtvDesc = {};
	rtvDesc.Format = ToDxgiFormat(dxTexture->GetFormat());
	rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
	rtvDesc.Texture2D.MipSlice = 0;
	rtvDesc.Texture2D.PlaneSlice = 0;

	GetImpl()->device->CreateRenderTargetView(
		resource->resource.Get(),
		&rtvDesc,
		{ dest.cpu.ptr });
}

void DX12Device::WriteDepthStencilView(RHITexture* texture, DsvHandle dest)
{
	if (texture == nullptr || dest.cpu.ptr == 0)
	{
		return;
	}

	auto* dxTexture = static_cast<DX12Texture*>(texture);
	ResourceImpl* resource = dxTexture->GetResourceImpl();
	if (resource == nullptr || resource->resource == nullptr)
	{
		return;
	}

	D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
	dsvDesc.Format = ToDxgiFormat(dxTexture->GetDepthStencilViewFormat());
	dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	dsvDesc.Flags = D3D12_DSV_FLAG_NONE;
	dsvDesc.Texture2D.MipSlice = 0;

	GetImpl()->device->CreateDepthStencilView(
		resource->resource.Get(),
		&dsvDesc,
		{ dest.cpu.ptr });
}

void DX12Device::WriteConstantBufferView(
	RHIBuffer* buffer,
	CpuDescHandle destCpuHandle,
	uint32_t bufferSizeInBytes)
{
	if (buffer == nullptr || destCpuHandle.ptr == 0 || bufferSizeInBytes == 0)
	{
		return;
	}

	ResourceImpl* resource = nullptr;
	if (auto* vertexBuffer = dynamic_cast<RHIVertexBuffer*>(buffer))
	{
		resource = static_cast<DX12VertexBuffer*>(vertexBuffer)->GetBufferResourceImpl();
	}
	else if (auto* indexBuffer = dynamic_cast<RHIIndexBuffer*>(buffer))
	{
		resource = static_cast<DX12IndexBuffer*>(indexBuffer)->GetBufferResourceImpl();
	}
	else if (auto* constantBuffer = dynamic_cast<RHIConstantBuffer*>(buffer))
	{
		resource = static_cast<DX12ConstantBuffer*>(constantBuffer)->GetBufferResourceImpl();
	}

	if (resource == nullptr || resource->resource == nullptr)
	{
		return;
	}

	D3D12_CONSTANT_BUFFER_VIEW_DESC cbvDesc = {};
	cbvDesc.BufferLocation = resource->resource->GetGPUVirtualAddress();
	cbvDesc.SizeInBytes = (bufferSizeInBytes + 255u) & ~255u;

	GetImpl()->device->CreateConstantBufferView(&cbvDesc, { destCpuHandle.ptr });
}

void DX12Device::WriteConstantBufferView(
	RHIUploadBuffer* upload,
	size_t offset,
	uint32_t sizeInBytes,
	CpuDescHandle destCpuHandle)
{
	if (upload == nullptr || destCpuHandle.ptr == 0 || sizeInBytes == 0)
	{
		return;
	}

	auto* dxUpload = static_cast<DX12UploadBuffer*>(upload);
	if (dxUpload->GetImpl()->resource == nullptr)
	{
		return;
	}

	D3D12_CONSTANT_BUFFER_VIEW_DESC cbvDesc = {};
	cbvDesc.BufferLocation = dxUpload->GetImpl()->resource->GetGPUVirtualAddress() + offset;
	cbvDesc.SizeInBytes = (sizeInBytes + 255u) & ~255u;

	GetImpl()->device->CreateConstantBufferView(&cbvDesc, { destCpuHandle.ptr });
}

Result<std::unique_ptr<RHIDescriptorAllocator>> DX12Device::CreateDescriptorAllocator(uint32_t numDescriptors)
{
	return CastResourceResult<RHIDescriptorAllocator, DX12DescriptorAllocator>(
		DX12DescriptorAllocator::Create(numDescriptors, this));
}

Result<std::unique_ptr<RHITransientDescriptorAllocator>> DX12Device::CreateTransientDescriptorAllocator(
	uint32_t numDescriptors)
{
	return CastResourceResult<RHITransientDescriptorAllocator, DX12TransientDescriptorAllocator>(
		DX12TransientDescriptorAllocator::Create(numDescriptors, this));
}

Result<std::unique_ptr<RHIBindlessTextureAllocator>> DX12Device::CreateBindlessTextureAllocator(
	uint32_t persistentCount,
	uint32_t transientCountPerFrame,
	uint32_t frameCount)
{
	return CastResourceResult<RHIBindlessTextureAllocator, DX12BindlessTextureAllocator>(
		DX12BindlessTextureAllocator::Create(this, persistentCount, transientCountPerFrame, frameCount));
}

Result<std::unique_ptr<RHIUploadBuffer>> DX12Device::CreateUploadBuffer(size_t capacityInBytes)
{
	return CastResourceResult<RHIUploadBuffer, DX12UploadBuffer>(DX12UploadBuffer::Create(capacityInBytes, this));
}

Result<std::unique_ptr<RHIStagingUploader>> DX12Device::CreateStagingUploader(size_t capacityInBytes)
{
	return CastResourceResult<RHIStagingUploader, DX12StagingUploader>(
		DX12StagingUploader::Create(this, capacityInBytes));
}

Result<std::unique_ptr<RHIDSVAllocator>> DX12Device::CreateDSVAllocator(uint32_t numDescriptors)
{
	return CastResourceResult<RHIDSVAllocator, DX12DSVAllocator>(DX12DSVAllocator::Create(numDescriptors, this));
}

Result<std::unique_ptr<RHIRTVAllocator>> DX12Device::CreateRTVAllocator(uint32_t numDescriptors)
{
	return CastResourceResult<RHIRTVAllocator, DX12RTVAllocator>(DX12RTVAllocator::Create(numDescriptors, this));
}

Result<std::unique_ptr<RHIRootSignature>> DX12Device::CreateRootSignature(const RHIRootSignatureLayout& layout)
{
	return CastResourceResult<RHIRootSignature, DX12RootSignature>(DX12RootSignature::Create(this, layout));
}

Result<std::unique_ptr<RHIPipelineState>> DX12Device::CreatePipelineState(const RHIPipelineDesc& pipelineDesc)
{
	return CastResourceResult<RHIPipelineState, DX12PipelineState>(DX12PipelineState::Create(pipelineDesc, this));
}

Result<std::unique_ptr<RHIPipelineState>> DX12Device::CreateComputePipelineState(
	const RHIComputePipelineDesc& pipelineDesc)
{
	return CastResourceResult<RHIPipelineState, DX12PipelineState>(DX12PipelineState::Create(pipelineDesc, this));
}

Result<std::unique_ptr<RHIFence>> DX12Device::CreateFence()
{
	return CastResourceResult<RHIFence, DX12Fence>(DX12Fence::Create(this));
}

Result<std::unique_ptr<RHIImGui>> DX12Device::CreateImGui(const RHIImGuiDesc& desc)
{
	return CastResourceResult<RHIImGui, DX12ImGui>(DX12ImGui::Create(this, desc));
}

#include "DX12CommandList.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/RHI/DX12/Command/CommandImpl.h"
#include "Runtime/RHI/DX12/Common/DX12Format.h"
#include "Runtime/RHI/DX12/Debug/DX12GpuMarkers.h"
#include "Runtime/RHI/DX12/Debug/DX12GpuNaming.h"
#include "Runtime/RHI/DX12/Device/DX12Device.h"
#include "Runtime/RHI/DX12/Device/DeviceImpl.h"
#include "Runtime/RHI/DX12/Memory/DX12Buffer.h"
#include "Runtime/RHI/DX12/Memory/DX12UploadBuffer.h"
#include "Runtime/RHI/DX12/Resource/DX12Texture.h"
#include "Runtime/RHI/DX12/Resource/ResourceImpl.h"
#include "Runtime/RHI/Interface/RHIBuffer.h"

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

CommandListImpl* DX12CommandList::GetImpl() const
{
	return m_impl.get();
}

DX12CommandList* DX12CommandList::From(RHICommandList* commandList)
{
	return dynamic_cast<DX12CommandList*>(commandList);
}

const DX12CommandList* DX12CommandList::From(const RHICommandList* commandList)
{
	return dynamic_cast<const DX12CommandList*>(commandList);
}

bool DX12CommandList::IsValid() const
{
	return m_impl != nullptr && m_impl->commandAllocator != nullptr && m_impl->commandList != nullptr;
}

DX12CommandList::DX12CommandList(const DX12Device* dxDevice, Type type)
	: m_impl(std::make_unique<CommandListImpl>())
{
	if (dxDevice == nullptr || dxDevice->GetImpl() == nullptr || dxDevice->GetImpl()->device == nullptr)
	{
		return;
	}

	ID3D12Device* device = dxDevice->GetImpl()->device.Get();
	const bool copyList = type == Type::Copy;
	const D3D12_COMMAND_LIST_TYPE dxType = copyList
		? D3D12_COMMAND_LIST_TYPE_COPY
		: D3D12_COMMAND_LIST_TYPE_DIRECT;
	const char* typeName = copyList ? "Copy" : "Direct";
	ComPtr<ID3D12CommandAllocator> commandAllocator;
	const HRESULT allocatorHr = device->CreateCommandAllocator(dxType, IID_PPV_ARGS(&commandAllocator));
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
		dxType,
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
	DX12GpuNaming::SetName(commandAllocator.Get(), std::format("CmdAllocator/{}/{}", typeName, instanceId));
	DX12GpuNaming::SetName(commandList.Get(), std::format("CmdList/{}/{}", typeName, instanceId));
}

DX12CommandList::~DX12CommandList()
{
	if (m_isRecording)
	{
		Close();
	}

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

bool DX12CommandList::Reset()
{
	if (m_isRecording)
	{
		LOG_ERROR(LogCategory::RHI, "Command list reset requires a closed command list");
		return false;
	}
	if (m_impl == nullptr || m_impl->commandAllocator == nullptr || m_impl->commandList == nullptr)
	{
		return false;
	}

	const HRESULT allocatorHr = m_impl->commandAllocator->Reset();
	if (FAILED(allocatorHr))
	{
		LOG_ERROR_F(LogCategory::RHI, "Command allocator reset failed: {:#x}", static_cast<uint32_t>(allocatorHr));
		return false;
	}

	const HRESULT listHr = m_impl->commandList->Reset(m_impl->commandAllocator.Get(), nullptr);
	if (FAILED(listHr))
	{
		LOG_ERROR_F(LogCategory::RHI, "Command list reset failed: {:#x}", static_cast<uint32_t>(listHr));
		return false;
	}

	m_isRecording = true;
	return true;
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

void DX12CommandList::BeginDebugEvent(const char* name)
{
	DX12GpuMarkers::BeginEvent(m_impl != nullptr ? m_impl->commandList.Get() : nullptr, name);
}

void DX12CommandList::EndDebugEvent()
{
	DX12GpuMarkers::EndEvent(m_impl != nullptr ? m_impl->commandList.Get() : nullptr);
}

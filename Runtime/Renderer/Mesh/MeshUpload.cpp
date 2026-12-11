#include "Runtime/Renderer/Mesh/MeshUpload.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Common/RHIResource.h"
#include "Runtime/RHI/Interface/RHIStagingUploader.h"
#include "Runtime/RHI/Interface/RHIDevice.h"
#include "Runtime/RHI/Interface/RHICopyCommandList.h"
#include "Runtime/RHI/Interface/RHIFence.h"

namespace
{
size_t GetIndexStride(IndexFormat format)
{
	return format == IndexFormat::R16_UINT ? sizeof(uint16_t) : sizeof(uint32_t);
}
} // namespace

MeshUpload::MeshUpload(RHIDevice* device)
	: m_device(device)
{
}

Result<std::unique_ptr<Mesh>> MeshUpload::CreateMesh(
	const MeshUploadDesc& desc,
	RHIStagingUploader* stagingUploader,
	RHICopyCommandList* copyCommandList,
	RHIFence* copyFence) const
{
	if (m_device == nullptr || stagingUploader == nullptr || copyCommandList == nullptr)
	{
		return FailInternal<std::unique_ptr<Mesh>>(
			LogCategory::Renderer,
			ErrorCode::InvalidArgument,
			"Mesh upload requires a valid device, staging uploader, and copy command list");
	}

	const size_t vertexBytes = desc.vertices.size();
	const size_t indexBytes = desc.indices.size();
	if (vertexBytes == 0 || indexBytes == 0 || desc.vertexStride == 0)
	{
		return FailRuntime<std::unique_ptr<Mesh>>(
			LogCategory::Asset,
			ErrorCode::InvalidArgument,
			"Mesh upload requires non-empty vertex and index data");
	}

	RHIStagingAllocation vertexAllocation = stagingUploader->Allocate(vertexBytes, 16, copyFence);
	RHIStagingAllocation indexAllocation = stagingUploader->Allocate(indexBytes, 16, copyFence);
	if (vertexAllocation.upload == nullptr ||
		indexAllocation.upload == nullptr ||
		vertexAllocation.cpuAddress == nullptr ||
		indexAllocation.cpuAddress == nullptr ||
		vertexAllocation.size < vertexBytes ||
		indexAllocation.size < indexBytes)
	{
		return FailRuntime<std::unique_ptr<Mesh>>(
			LogCategory::Renderer,
			ErrorCode::OutOfMemory,
			"Upload buffer allocation failed for mesh data");
	}

	std::memcpy(vertexAllocation.cpuAddress, desc.vertices.data(), vertexBytes);
	std::memcpy(indexAllocation.cpuAddress, desc.indices.data(), indexBytes);

	RHIBufferDesc vertexDesc{};
	vertexDesc.Size = vertexBytes;
	vertexDesc.MemoryType = ERHIMemoryType::Default;
	vertexDesc.DebugName = desc.DebugName;

	RHIBufferDesc indexDesc{};
	indexDesc.Size = indexBytes;
	indexDesc.MemoryType = ERHIMemoryType::Default;
	indexDesc.DebugName = desc.DebugName;

	auto mesh = std::make_unique<Mesh>();
	auto vertexResult = m_device->CreateVertexBuffer(vertexDesc, desc.vertexStride);
	if (!vertexResult)
	{
		return MakeFail<std::unique_ptr<Mesh>>(
			vertexResult.error.code,
			vertexResult.error.message);
	}

	auto indexResult = m_device->CreateIndexBuffer(indexDesc, desc.indexFormat);
	if (!indexResult)
	{
		return MakeFail<std::unique_ptr<Mesh>>(
			indexResult.error.code,
			indexResult.error.message);
	}

	mesh->vertexBuffer = std::move(vertexResult.value);
	mesh->indexBuffer = std::move(indexResult.value);
	mesh->layoutId = desc.layoutId;
	mesh->submeshes = desc.submeshes;
	mesh->bounds = desc.bounds;

	copyCommandList->CopyBufferRegion(
		mesh->vertexBuffer.get(),
		0,
		vertexAllocation.upload,
		vertexAllocation.offset,
		vertexBytes);
	copyCommandList->CopyBufferRegion(
		mesh->indexBuffer.get(),
		0,
		indexAllocation.upload,
		indexAllocation.offset,
		indexBytes);

	if (mesh->submeshes.empty() && desc.indexCount > 0)
	{
		SubmeshRange range{};
		range.indexStart = 0;
		range.indexCount = desc.indexCount;
		mesh->submeshes.push_back(range);
	}

	return MakeOk(std::move(mesh));
}

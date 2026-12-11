#include "Runtime/Renderer/Mesh/MeshSystemServices.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Interface/RHIStagingUploader.h"
#include "Runtime/RHI/Interface/RHICopyCommandList.h"
#include "Runtime/RHI/Interface/RHIFence.h"

Result<std::unique_ptr<MeshSystemServices>> MeshSystemServices::Create(RHIDevice* device)
{
	if (device == nullptr)
	{
		return FailInternal<std::unique_ptr<MeshSystemServices>>(
			LogCategory::Renderer,
			ErrorCode::InvalidArgument,
			"MeshSystemServices requires a valid RHIDevice");
	}
	return MakeOk(std::unique_ptr<MeshSystemServices>(new MeshSystemServices(device)));
}

MeshSystemServices::MeshSystemServices(RHIDevice* device)
	: m_upload(device)
{
}

Result<MeshHandle> MeshSystemServices::UploadMesh(
	const MeshUploadDesc& desc,
	RHIStagingUploader* stagingUploader,
	RHICopyCommandList* copyCommandList,
	RHIFence* copyFence)
{
	auto meshResult = m_upload.CreateMesh(desc, stagingUploader, copyCommandList, copyFence);
	if (!meshResult)
	{
		return MakeFail<MeshHandle>(meshResult.error.code, meshResult.error.message);
	}
	return MakeOk(m_pool.Add(std::move(meshResult.value)));
}

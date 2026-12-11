#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Mesh/MeshPool.h"
#include "Runtime/Renderer/Mesh/MeshUpload.h"

#include <memory>

class RHIDevice;
class RHIStagingUploader;
class RHICopyCommandList;
class RHIFence;

class MeshSystemServices
{
public:
	static Result<std::unique_ptr<MeshSystemServices>> Create(RHIDevice* device);

	[[nodiscard]] MeshPool& GetPool() noexcept { return m_pool; }
	[[nodiscard]] const MeshPool& GetPool() const noexcept { return m_pool; }

	[[nodiscard]] MeshUpload& GetUpload() noexcept { return m_upload; }
	[[nodiscard]] const MeshUpload& GetUpload() const noexcept { return m_upload; }

	[[nodiscard]] Result<MeshHandle> UploadMesh(
		const MeshUploadDesc& desc,
		RHIStagingUploader* stagingUploader,
		RHICopyCommandList* copyCommandList,
		RHIFence* copyFence);

	[[nodiscard]] Mesh* GetMesh(MeshHandle handle) { return m_pool.Get(handle); }

private:
	explicit MeshSystemServices(RHIDevice* device);

	MeshPool m_pool{};
	MeshUpload m_upload;
};

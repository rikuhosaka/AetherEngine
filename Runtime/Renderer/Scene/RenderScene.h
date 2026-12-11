#pragma once

#include "Runtime/Renderer/Scene/RenderPlaceholders.h"
#include "Runtime/Renderer/Scene/RenderSceneTypes.h"

#include <filesystem>
#include <span>
#include <unordered_map>
#include <vector>

class MaterialSystemServices;
class RenderResourceServices;
class RHIFence;
class RHICopyCommandList;
class RHIStagingUploader;

class RenderScene
{
public:
	void SetShaderRoot(const std::filesystem::path& shaderRoot) { m_shaderRoot = shaderRoot; }

	void BeginFrame();

	void Build(
		const RenderFrame& frame,
		uint32_t frameSlot,
		uint64_t frameNumber,
		RHIStagingUploader* stagingUploader,
		RHICopyCommandList* copyCommandList,
		RHIFence* copyFence,
		RenderResourceServices& resources);

	[[nodiscard]] const RenderFrameSnapshot& GetSnapshot() const noexcept { return m_snapshot; }
	[[nodiscard]] bool ArePlaceholdersInitialized() const noexcept { return m_placeholders.IsInitialized(); }
	[[nodiscard]] bool InitializePlaceholders(
		RenderResourceServices& resources,
		RHIStagingUploader* stagingUploader,
		RHICopyCommandList* copyCommandList,
		RHIFence* copyFence,
		const std::filesystem::path& shaderRoot);
	void AssignPlaceholderCopyFence(RenderResourceServices& resources, uint64_t fenceValue);

private:
	struct MaterialInstanceCacheEntry
	{
		MaterialHandle material{};
		StoredMaterialParameterOverrides overrides{};
		std::vector<TextureHandle> resolvedTextures{};
		std::vector<std::vector<std::byte>> constantBuffers{};
		MaterialInstanceHandle instance{};
		uint64_t lastUsedFrame = 0;
	};

	struct RenderObjectIdHash
	{
		size_t operator()(RenderObjectId id) const noexcept
		{
			return (static_cast<size_t>(id.Generation) << 32) | static_cast<size_t>(id.Index);
		}
	};

	[[nodiscard]] MaterialInstanceHandle ResolveMaterialInstance(
		RenderObjectId objectId,
		MaterialHandle material,
		const StoredMaterialParameterOverrides& overrides,
		std::span<const TextureHandle> resolvedTextures,
		std::span<const std::vector<std::byte>> constantBuffers,
		RenderResourceServices& resources,
		const RenderPlaceholderResources& placeholders,
		uint64_t frameNumber);

	void ReleaseStaleMaterialInstances(MaterialSystemServices& materialServices, uint64_t frameNumber);

	std::filesystem::path m_shaderRoot{};
	RenderFrameSnapshot m_snapshot{};
	RenderPlaceholders m_placeholders{};
	std::unordered_map<RenderObjectId, MaterialInstanceCacheEntry, RenderObjectIdHash> m_instanceCache{};
};

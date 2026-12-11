#pragma once

#include "Runtime/Renderer/Material/MaterialTypes.h"
#include "Runtime/Renderer/Mesh/MeshTypes.h"
#include "Runtime/Renderer/Texture/TextureTypes.h"

#include <filesystem>

class FrameContext;
class RenderResourceServices;
class RHIStagingUploader;
class RHICopyCommandList;
class RHIFence;

struct RenderPlaceholderResources
{
	MeshHandle mesh{};
	MaterialHandle material{};
	TextureHandle texture{};
	TextureHandle normalTexture{};
	TextureHandle specularTexture{};
	TextureHandle roughnessTexture{};
	TextureHandle metallicTexture{};
	MaterialInstanceHandle materialInstance{};
};

class RenderPlaceholders
{
public:
	[[nodiscard]] bool EnsureInitialized(
		RenderResourceServices& resources,
		RHIStagingUploader* stagingUploader,
		RHICopyCommandList* copyCommandList,
		RHIFence* copyFence,
		const std::filesystem::path& shaderRoot,
		std::string* outError = nullptr);

	[[nodiscard]] const RenderPlaceholderResources& Get() const noexcept { return m_resources; }
	[[nodiscard]] bool IsInitialized() const noexcept { return m_initialized; }
	void AssignCopyFence(RenderResourceServices& resources, uint64_t fenceValue);

private:
	RenderPlaceholderResources m_resources{};
	bool m_initialized = false;
};

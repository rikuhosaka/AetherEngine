#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Core/RendererConfig.h"
#include "Runtime/Renderer/Material/MaterialSystemServices.h"
#include "Runtime/Renderer/Mesh/MeshSystemServices.h"
#include "Runtime/Renderer/Texture/TextureSystemServices.h"

#include <memory>

class PipelineStateCache;
class RHIBindlessTextureAllocator;
class RHIDevice;
class RootSignatureCache;
class ShaderSystemServices;

class RenderResourceServices
{
public:
	static Result<std::unique_ptr<RenderResourceServices>> Create(
		RHIDevice* device,
		RHIBindlessTextureAllocator* bindlessTextures,
		ShaderSystemServices* shaderServices,
		RootSignatureCache* rootSignatureCache,
		PipelineStateCache* pipelineStateCache,
		const RendererConfig& rendererConfig);

	[[nodiscard]] MeshSystemServices& GetMeshServices() noexcept { return *m_meshServices; }
	[[nodiscard]] TextureSystemServices& GetTextureServices() noexcept { return *m_textureServices; }
	[[nodiscard]] MaterialSystemServices& GetMaterialServices() noexcept { return *m_materialServices; }

private:
	RenderResourceServices(
		std::unique_ptr<MeshSystemServices> meshServices,
		std::unique_ptr<TextureSystemServices> textureServices,
		std::unique_ptr<MaterialSystemServices> materialServices);

	std::unique_ptr<MeshSystemServices> m_meshServices{};
	std::unique_ptr<TextureSystemServices> m_textureServices{};
	std::unique_ptr<MaterialSystemServices> m_materialServices{};
};

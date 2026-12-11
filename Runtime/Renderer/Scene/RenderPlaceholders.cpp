#include "Runtime/Renderer/Scene/RenderPlaceholders.h"

#include "Interface/RHIStagingUploader.h"
#include "Interface/RHICopyCommandList.h"
#include "Interface/RHIFence.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Material/MaterialSystemServices.h"
#include "Runtime/Renderer/Material/MaterialTypes.h"
#include "Runtime/Renderer/Mesh/MeshSystemServices.h"
#include "Runtime/Renderer/Mesh/MeshUpload.h"
#include "Runtime/Renderer/Resource/RenderResourceServices.h"
#include "Runtime/Renderer/Texture/TextureSystemServices.h"
#include "Runtime/Renderer/Texture/TextureUpload.h"
#include "Runtime/RHI/Common/RHIInput.h"

#include <array>
#include <cstring>

namespace
{
struct PositionTexVertex
{
	float position[3];
	float uv[2];
};

struct SceneConstants
{
	float mvp[16];
};

struct MaterialConstants
{
	float tint[4];
};

void MakeIdentity(float* outMatrix4x4)
{
	std::memset(outMatrix4x4, 0, sizeof(float) * 16);
	outMatrix4x4[0] = 1.0f;
	outMatrix4x4[5] = 1.0f;
	outMatrix4x4[10] = 1.0f;
	outMatrix4x4[15] = 1.0f;
}
} // namespace

bool RenderPlaceholders::EnsureInitialized(
	RenderResourceServices& resources,
	RHIStagingUploader* stagingUploader,
	RHICopyCommandList* copyCommandList,
	RHIFence* copyFence,
	const std::filesystem::path& shaderRoot,
	std::string* outError)
{
	if (m_initialized)
	{
		return true;
	}

	if (copyCommandList == nullptr)
	{
		if (outError != nullptr)
		{
			*outError = "RenderPlaceholders requires a valid command list";
		}
		return false;
	}

	const std::array<PositionTexVertex, 4> vertices = {
		PositionTexVertex{ { -0.5f, 0.5f, 0.0f }, { 0.0f, 0.0f } },
		PositionTexVertex{ { 0.5f, 0.5f, 0.0f }, { 1.0f, 0.0f } },
		PositionTexVertex{ { 0.5f, -0.5f, 0.0f }, { 1.0f, 1.0f } },
		PositionTexVertex{ { -0.5f, -0.5f, 0.0f }, { 0.0f, 1.0f } },
	};
	const std::array<uint32_t, 6> indices = { 0, 1, 2, 0, 2, 3 };

	MeshUploadDesc meshDesc{};
	meshDesc.vertices = std::span<const std::byte>(
		reinterpret_cast<const std::byte*>(vertices.data()),
		vertices.size() * sizeof(PositionTexVertex));
	meshDesc.indices = std::span<const std::byte>(
		reinterpret_cast<const std::byte*>(indices.data()),
		indices.size() * sizeof(uint32_t));
	meshDesc.vertexStride = sizeof(PositionTexVertex);
	meshDesc.vertexCount = static_cast<uint32_t>(vertices.size());
	meshDesc.indexCount = static_cast<uint32_t>(indices.size());
	meshDesc.indexFormat = IndexFormat::R32_UINT;
	meshDesc.layoutId = VertexLayoutId::PositionTex;

	auto meshResult = resources.GetMeshServices().UploadMesh(meshDesc, stagingUploader, copyCommandList, copyFence);
	if (!meshResult)
	{
		if (outError != nullptr)
		{
			*outError = meshResult.error.message;
		}
		return false;
	}
	m_resources.mesh = meshResult.value;

	const std::array<std::byte, 4> whitePixel = {
		std::byte{ 255 },
		std::byte{ 255 },
		std::byte{ 255 },
		std::byte{ 255 },
	};
	TextureUploadDesc textureDesc{};
	textureDesc.width = 1;
	textureDesc.height = 1;
	TextureMipData mip{};
	mip.width = 1;
	mip.height = 1;
	mip.rowPitch = 4;
	mip.pixels = whitePixel;
	textureDesc.mips.push_back(mip);

	auto textureResult = resources.GetTextureServices().UploadTexture(
		textureDesc,
		stagingUploader,
		copyCommandList,
		copyFence);
	if (!textureResult)
	{
		if (outError != nullptr)
		{
			*outError = textureResult.error.message;
		}
		return false;
	}
	m_resources.texture = textureResult.value;

	const std::array<std::byte, 4> flatNormalPixel = {
		std::byte{ 128 },
		std::byte{ 128 },
		std::byte{ 255 },
		std::byte{ 255 },
	};
	TextureUploadDesc normalTextureDesc{};
	normalTextureDesc.width = 1;
	normalTextureDesc.height = 1;
	TextureMipData normalMip{};
	normalMip.width = 1;
	normalMip.height = 1;
	normalMip.rowPitch = 4;
	normalMip.pixels = flatNormalPixel;
	normalTextureDesc.mips.push_back(normalMip);

	auto normalTextureResult = resources.GetTextureServices().UploadTexture(
		normalTextureDesc,
		stagingUploader,
		copyCommandList,
		copyFence);
	if (!normalTextureResult)
	{
		if (outError != nullptr)
		{
			*outError = normalTextureResult.error.message;
		}
		return false;
	}
	m_resources.normalTexture = normalTextureResult.value;

	TextureUploadDesc specularTextureDesc{};
	specularTextureDesc.width = 1;
	specularTextureDesc.height = 1;
	TextureMipData specularMip{};
	specularMip.width = 1;
	specularMip.height = 1;
	specularMip.rowPitch = 4;
	specularMip.pixels = whitePixel;
	specularTextureDesc.mips.push_back(specularMip);

	auto specularTextureResult = resources.GetTextureServices().UploadTexture(
		specularTextureDesc,
		stagingUploader,
		copyCommandList,
		copyFence);
	if (!specularTextureResult)
	{
		if (outError != nullptr)
		{
			*outError = specularTextureResult.error.message;
		}
		return false;
	}
	m_resources.specularTexture = specularTextureResult.value;

	TextureUploadDesc roughnessTextureDesc{};
	roughnessTextureDesc.width = 1;
	roughnessTextureDesc.height = 1;
	TextureMipData roughnessMip{};
	roughnessMip.width = 1;
	roughnessMip.height = 1;
	roughnessMip.rowPitch = 4;
	roughnessMip.pixels = whitePixel;
	roughnessTextureDesc.mips.push_back(roughnessMip);

	auto roughnessTextureResult = resources.GetTextureServices().UploadTexture(
		roughnessTextureDesc,
		stagingUploader,
		copyCommandList,
		copyFence);
	if (!roughnessTextureResult)
	{
		if (outError != nullptr)
		{
			*outError = roughnessTextureResult.error.message;
		}
		return false;
	}
	m_resources.roughnessTexture = roughnessTextureResult.value;

	const std::array<std::byte, 4> blackPixel = {
		std::byte{ 0 },
		std::byte{ 0 },
		std::byte{ 0 },
		std::byte{ 255 },
	};
	TextureUploadDesc metallicTextureDesc{};
	metallicTextureDesc.width = 1;
	metallicTextureDesc.height = 1;
	TextureMipData metallicMip{};
	metallicMip.width = 1;
	metallicMip.height = 1;
	metallicMip.rowPitch = 4;
	metallicMip.pixels = blackPixel;
	metallicTextureDesc.mips.push_back(metallicMip);

	auto metallicTextureResult = resources.GetTextureServices().UploadTexture(
		metallicTextureDesc,
		stagingUploader,
		copyCommandList,
		copyFence);
	if (!metallicTextureResult)
	{
		if (outError != nullptr)
		{
			*outError = metallicTextureResult.error.message;
		}
		return false;
	}
	m_resources.metallicTexture = metallicTextureResult.value;

	MaterialCreateDesc materialDesc{};
	materialDesc.vertexShaderPath = shaderRoot / "SimpleVS.hlsl";
	materialDesc.pixelShaderPath = shaderRoot / "SimplePS.hlsl";
	materialDesc.vertexEntryPoint = "SimpleVS";
	materialDesc.pixelEntryPoint = "SimplePS";
	materialDesc.inputLayout = InputLayoutType::PositionTex;
	materialDesc.requiredLayout = VertexLayoutId::PositionTex;

	const Result<MaterialHandle> materialResult =
		resources.GetMaterialServices().CreateMaterial(materialDesc);
	if (!materialResult)
	{
		if (outError != nullptr)
		{
			*outError = materialResult.error.message;
		}
		return false;
	}
	m_resources.material = materialResult.value;

	SceneConstants sceneConstants{};
	MakeIdentity(sceneConstants.mvp);

	MaterialConstants materialConstants{};
	materialConstants.tint[0] = 1.0f;
	materialConstants.tint[1] = 1.0f;
	materialConstants.tint[2] = 1.0f;
	materialConstants.tint[3] = 1.0f;

	const std::array<std::span<const std::byte>, 2> constantBuffers = {
		std::span<const std::byte>(
			reinterpret_cast<const std::byte*>(&sceneConstants),
			sizeof(sceneConstants)),
		std::span<const std::byte>(
			reinterpret_cast<const std::byte*>(&materialConstants),
			sizeof(materialConstants)),
	};

	const std::array<TextureHandle, 1> textures = { m_resources.texture };
	m_resources.materialInstance = resources.GetMaterialServices().CreateInstance(
		m_resources.material,
		textures,
		constantBuffers);
	if (!m_resources.materialInstance.IsValid())
	{
		if (outError != nullptr)
		{
			*outError = "Failed to create placeholder material instance";
		}
		return false;
	}

	m_initialized = true;
	return true;
}

void RenderPlaceholders::AssignCopyFence(RenderResourceServices& resources, uint64_t fenceValue)
{
	if (!m_initialized || fenceValue == 0)
	{
		return;
	}

	MeshSystemServices& meshes = resources.GetMeshServices();
	TextureSystemServices& textures = resources.GetTextureServices();
	if (Mesh* mesh = meshes.GetMesh(m_resources.mesh))
	{
		mesh->copyFenceValue = fenceValue;
	}

	const TextureHandle textureHandles[] = {
		m_resources.texture,
		m_resources.normalTexture,
		m_resources.specularTexture,
		m_resources.roughnessTexture,
		m_resources.metallicTexture,
	};
	for (const TextureHandle textureHandle : textureHandles)
	{
		if (Texture* texture = textures.GetTexture(textureHandle))
		{
			texture->copyFenceValue = fenceValue;
		}
	}
}
